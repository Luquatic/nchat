// uichatmutedialog.cpp
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uichatmutedialog.h"

#include <algorithm>

#include "apputil.h"
#include "strutil.h"
#include "timeutil.h"
#include "uicolorconfig.h"
#include "uicontroller.h"
#include "uidrawutil.h"
#include "uikeyconfig.h"
#include "uikeyinput.h"
#include "uimodel.h"

UiChatMuteDialog::UiChatMuteDialog(const UiDialogParams &p_Params, bool p_Muted)
    : UiDialog(p_Params),
      m_Choices(p_Muted
                    ? decltype(m_Choices){{L"Unmute",
                                           SetChatMuteRequest::Choice::Unmute}}
                    : decltype(m_Choices){
                          {L"8 hours", SetChatMuteRequest::Choice::EightHours},
                          {L"1 week", SetChatMuteRequest::Choice::OneWeek},
                          {L"Always", SetChatMuteRequest::Choice::Always}}) {
  SetFooter("Enter | Esc");
}

bool UiChatMuteDialog::Run(SetChatMuteRequest::Choice &p_Choice) {
  const wint_t keyUp = UiKeyConfig::GetKeyCode("KEY_UP");
  const wint_t keyDown = UiKeyConfig::GetKeyCode("KEY_DOWN");
  const wint_t keyFocusIn = UiKeyConfig::GetKey("terminal_focus_in");
  const wint_t keyFocusOut = UiKeyConfig::GetKey("terminal_focus_out");
  const wint_t keyResize = UiKeyConfig::GetKey("terminal_resize");
  const wint_t keyQuit = UiKeyConfig::GetKey("quit");
  Draw();
  while (!AppUtil::IsTerminateRequested()) {
    const wint_t key = UiController::GetKey(50);
    if (m_Model->RefreshExpiredChatMutes(TimeUtil::GetCurrentTimeMSec())) {
      curs_set(0);
      DrawBorder();
      Draw();
    }
    if ((key == 27) || (key == keyQuit)) {
      return false;
    } else if (m_Win && UiKeyConfig::IsChatMuteKey(key)) {
      p_Choice = m_Choices.at(m_Index).second;
      return true;
    } else if (UiKeyInput::IsPasteKey(key)) {
      UiKeyInput::TakePaste();
    } else if ((key == keyUp) || (key == L'k')) {
      m_Index = std::max(m_Index - 1, 0);
      Draw();
    } else if ((key == keyDown) || (key == L'j')) {
      m_Index = std::min(m_Index + 1, (int)m_Choices.size() - 1);
      Draw();
    } else if ((key == keyFocusIn) || (key == keyFocusOut)) {
      m_Model->SetTerminalActive(key == keyFocusIn);
    } else if (key == keyResize) {
      Resize();
      Draw();
    }
  }
  return false;
}

void UiChatMuteDialog::Draw() {
  if (!m_Win)
    return;

  const int colorPair = UiColorConfig::GetOpaqueDialogColorPair();
  wbkgdset(m_Win, colorPair | ' ');
  werase(m_Win);
  const int offset = std::max(0, m_Index - m_H + 1);
  for (int i = offset; i < std::min(offset + m_H, (int)m_Choices.size()); ++i) {
    if (i == m_Index)
      wattron(m_Win, A_REVERSE);
    const std::wstring label =
        StrUtil::TrimPadWString(m_Choices.at(i).first, m_W);
    UiDrawUtil::AddWStr(m_Win, i - offset, 0, label, m_W);
    if (i == m_Index)
      wattroff(m_Win, A_REVERSE);
  }
  wrefresh(m_Win);
}

// uilistdialog.cpp
//
// Copyright (c) 2019-2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uilistdialog.h"

#include "apputil.h"
#include "numutil.h"
#include "strutil.h"
#include "timeutil.h"
#include "uicolorconfig.h"
#include "uiconfig.h"
#include "uicontroller.h"
#include "uidrawutil.h"
#include "uikeyconfig.h"
#include "uikeyinput.h"
#include "uimodel.h"
#include "uiview.h"

UiListDialog::UiListDialog(const UiDialogParams &p_Params, bool p_ShadeHidden)
    : UiDialog(p_Params), m_ShadeHidden(p_ShadeHidden),
      m_VimMode(UiConfig::GetBool("vim_mode")), m_FilterMode(!m_VimMode) {
  m_Model->SetListDialogActive(true);
}

UiListDialog::~UiListDialog() { m_Model->SetListDialogActive(false); }

bool UiListDialog::Run() {
  m_Model->Draw();
  curs_set(0); // needed as UiView::Draw() sets curs_set(1)
  UpdateFooter();

  Draw();
  int64_t lastTimerEvent = 0;
  while (m_Running && !AppUtil::IsTerminateRequested()) {
    wint_t key = UiController::GetKey(50);
    if (key != 0) {
      KeyHandler(key);
    }

    int64_t nowTime = TimeUtil::GetCurrentTimeMSec();
    if ((nowTime - lastTimerEvent) > 50) // need short check interval for timely
                                         // ui update after fetching data
    {
      lastTimerEvent = nowTime;
      if (OnTimer()) {
        Draw();
      }
    }
  }
  return m_Result;
}

void UiListDialog::KeyHandler(wint_t p_Key) {
  if (UiKeyInput::IsPasteKey(p_Key)) {
    const auto paste = UiKeyInput::TakePaste();
    if (m_FilterMode && paste.error.empty() &&
        UiTerminalPaste::ImageExtension(paste.mime).empty()) {
      for (wchar_t ch : StrUtil::ToWString(paste.data)) {
        if (StrUtil::IsValidTextKey(ch))
          m_FilterStr += ch;
      }
      UpdateList();
      UpdateFooter();
      Draw();
    }
    return;
  }

  static const wint_t keyEscape = 27;
  static wint_t keyCancel = UiKeyConfig::GetKey("cancel");
  static wint_t keyQuit = UiKeyConfig::GetKey("quit");
  static wint_t keyOtherCommandsHelp =
      UiKeyConfig::GetKey("other_commands_help");

  static wint_t keyLeft = UiKeyConfig::GetKey("left");
  static wint_t keyRight = UiKeyConfig::GetKey("right");
  static wint_t keyOk = UiKeyConfig::GetKey("ok");
  static wint_t keyPrevPage = UiKeyConfig::GetKey("prev_page");
  static wint_t keyNextPage = UiKeyConfig::GetKey("next_page");
  static wint_t keyDown = UiKeyConfig::GetKey("down");
  static wint_t keyUp = UiKeyConfig::GetKey("up");
  static wint_t keyEnd = UiKeyConfig::GetKey("end");
  static wint_t keyHome = UiKeyConfig::GetKey("home");
  static wint_t keyBackspace = UiKeyConfig::GetKey("backspace");
  static wint_t keyBackspaceAlt = UiKeyConfig::GetKey("backspace_alt");
  static wint_t keyTerminalFocusIn = UiKeyConfig::GetKey("terminal_focus_in");
  static wint_t keyTerminalFocusOut = UiKeyConfig::GetKey("terminal_focus_out");
  static wint_t keyTerminalResize = UiKeyConfig::GetKey("terminal_resize");

  bool isDirty = true;
  if (p_Key == keyTerminalResize) {
    Cleanup();
    m_Model->SetHelpOffset(0);
    m_Model->ReinitView();
    m_Model->Draw();
    curs_set(0);
    Init();
    UpdateList();
  } else if (p_Key == keyTerminalFocusIn) {
    m_Model->SetTerminalActive(true);
  } else if (p_Key == keyTerminalFocusOut) {
    m_Model->SetTerminalActive(false);
  } else if (m_VimMode && m_FilterMode && (p_Key == keyEscape)) {
    m_FilterStr.clear();
    m_FilterMode = false;
    UpdateList();
    UpdateFooter();
  } else if ((p_Key == keyEscape) || (p_Key == keyCancel)) {
    m_Result = false;
    m_Running = false;
  } else if (((p_Key == keyQuit) && (!m_VimMode || !m_FilterMode)) ||
             (m_VimMode && !m_FilterMode && (p_Key == L'q'))) {
    m_Result = false;
    m_Running = false;
  } else if (m_VimMode && m_FilterMode && (p_Key == keyOk)) {
    m_FilterMode = false;
    UpdateFooter();
    OnSelect();
  } else if (m_VimMode && !m_FilterMode && m_VimPendingG) {
    m_VimPendingG = false;
    if (p_Key == L'g') {
      m_Index = 0;
    }
  } else if (m_VimMode && !m_FilterMode &&
             (((p_Key >= L'1') && (p_Key <= L'9')) ||
              ((p_Key == L'0') && (m_VimCount > 0)))) {
    m_VimCount = (m_VimCount * 10) + (int)(p_Key - L'0');
    if (m_VimCount > 100000)
      m_VimCount = 100000;
    return;
  } else if (m_VimMode && !m_FilterMode && (p_Key == L'g')) {
    m_VimPendingG = true;
    return;
  } else if (m_VimMode && !m_FilterMode && (p_Key == L'G')) {
    m_Index = std::numeric_limits<int>::max();
  } else if ((p_Key == keyRight) || (p_Key == keyOk) ||
             (m_VimMode && !m_FilterMode && (p_Key == L'l'))) {
    OnSelect();
  } else if (p_Key == keyOtherCommandsHelp) {
    m_Model->SetHelpOffset(m_Model->GetHelpOffset() + 1);
    m_Model->Draw();
    curs_set(0);
  } else if ((p_Key == keyLeft) ||
             (m_VimMode && !m_FilterMode && (p_Key == L'h'))) {
    OnBack();
  } else if (p_Key == keyPrevPage) {
    m_Index -= m_H;
  } else if (p_Key == keyNextPage) {
    m_Index += m_H;
  } else if ((p_Key == keyUp) ||
             (m_VimMode && !m_FilterMode && (p_Key == L'k'))) {
    m_Index -= (p_Key == L'k') ? std::max(m_VimCount, 1) : 1;
  } else if ((p_Key == keyDown) ||
             (m_VimMode && !m_FilterMode && (p_Key == L'j'))) {
    m_Index += (p_Key == L'j') ? std::max(m_VimCount, 1) : 1;
  } else if (p_Key == keyHome) {
    m_Index = 0;
  } else if (p_Key == keyEnd) {
    m_Index = std::numeric_limits<int>::max();
  } else if (m_VimMode && !m_FilterMode && (p_Key == L'/')) {
    m_FilterMode = true;
    UpdateFooter();
  } else if (m_FilterMode &&
             ((p_Key == keyBackspace) || (p_Key == keyBackspaceAlt))) {
    if (m_FilterStr.size() > 0) {
      m_FilterStr.pop_back();
      UpdateList();
      UpdateFooter();
    }
  } else if (m_FilterMode && StrUtil::IsValidTextKey(p_Key)) {
    m_FilterStr += p_Key;
    UpdateList();
    UpdateFooter();
  } else {
    isDirty = false;
  }

  m_VimPendingG = false;
  m_VimCount = 0;
  m_Index = NumUtil::Bound(0, m_Index, std::max((int)m_Items.size() - 1, 0));

  if (isDirty) {
    Draw();
  }
}

void UiListDialog::Draw() {
  static int colorPair = UiColorConfig::GetColorPair("dialog_color");
  static int indexColorPair = UiColorConfig::GetColorPair("dialog_index_color");
  static int shadedColorPair =
      UiColorConfig::GetColorPair("dialog_shaded_color");
  static int attribute = UiColorConfig::GetAttribute("dialog_attr");
  static int attributeSelected =
      UiColorConfig::GetAttribute("dialog_attr_selected");
  static bool hasColorSelected =
      UiColorConfig::HasColor("dialog_color_selected");
  static int colorPairSelected =
      hasColorSelected ? UiColorConfig::GetColorPair("dialog_color_selected")
                       : colorPair;
  static std::wstring hiddenIndicator = L".";

  werase(m_Win);
  wbkgd(m_Win, colorPair | ' ');
  wattron(m_Win, attribute | colorPair);

  int offset = NumUtil::Bound(0, (m_Index - (m_H / 2)),
                              std::max(0, ((int)m_Items.size() - m_H)));
  const int indexWidth =
      (int)std::to_wstring(std::max((int)m_Items.size() - 1, 0)).size();
  const int prefixWidth = indexWidth + 2;
  for (int i = offset; i < std::min((offset + m_H), (int)m_Items.size()); ++i) {
    const std::wstring &wdisp = m_Items.at(i);
    const bool isSelected = (i == m_Index);
    const bool isSelectedColor = isSelected && hasColorSelected;
    const bool isShaded = m_ShadeHidden && !isSelectedColor &&
                          (wdisp.rfind(hiddenIndicator, 0) == 0);
    const int rowColorPair = isShaded ? shadedColorPair : colorPair;
    const int relativePosition = (i >= m_Index) ? (i - m_Index) : (m_Index - i);
    std::wstring relativeIndex = std::to_wstring(relativePosition);
    relativeIndex = std::wstring(indexWidth - (int)relativeIndex.size(), L' ') +
                    relativeIndex + L"  ";

    if (isShaded) {
      wattroff(m_Win, colorPair);
      wattron(m_Win, shadedColorPair);
    }

    wattroff(m_Win, rowColorPair);
    wattroff(m_Win, attribute);
    wattron(m_Win, indexColorPair);
    mvwaddnwstr(m_Win, (i - offset), 0, relativeIndex.c_str(),
                std::min(prefixWidth, m_W));
    wattroff(m_Win, indexColorPair);
    wattron(m_Win, attribute | rowColorPair);
    if (isSelected) {
      wattroff(m_Win, attribute);
      wattron(m_Win, attributeSelected);
      if (isSelectedColor) {
        wattroff(m_Win, colorPair);
        wattron(m_Win, colorPairSelected);
      }
    }

    const int itemWidth = std::max(m_W - prefixWidth, 0);
    if (itemWidth > 0) {
      const std::wstring item = StrUtil::TrimPadWString(wdisp, itemWidth);
      UiDrawUtil::AddWStr(m_Win, (i - offset), prefixWidth, item, itemWidth);
    }

    if (isSelected) {
      wattroff(m_Win, attributeSelected);
      wattron(m_Win, attribute);
      if (isSelectedColor) {
        wattroff(m_Win, colorPairSelected);
        wattron(m_Win, colorPair);
      }
    }

    if (isShaded) {
      wattroff(m_Win, shadedColorPair);
      wattron(m_Win, colorPair);
    }
  }

  wattroff(m_Win, attribute | colorPair);
  wrefresh(m_Win);
}

void UiListDialog::UpdateFooter() {
  static const bool listdialogShowFilter =
      UiConfig::GetBool("listdialog_show_filter");
  if (listdialogShowFilter) {
    if (m_VimMode && !m_FilterMode) {
      SetFooter("Filter: / | Close: Esc");
    } else {
      SetFooter("Filter: " + StrUtil::ToString(m_FilterStr) +
                (m_VimMode ? " | Cancel: Esc" : ""));
    }
  }
}

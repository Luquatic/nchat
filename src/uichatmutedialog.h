// uichatmutedialog.h
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <memory>
#include <utility>
#include <vector>

#include <ncurses.h>

#include "protocol.h"

class UiModel;
struct UiChatListItem;

class UiChatMuteDialog {
public:
  UiChatMuteDialog(UiModel &p_Model, const UiChatListItem &p_Target,
                   bool p_Muted);
  ~UiChatMuteDialog();
  bool Run(SetChatMuteRequest::Choice &p_Choice);

private:
  bool Draw(bool p_Resize);

  UiModel &m_Model;
  const UiChatListItem &m_Target;
  const std::vector<std::pair<std::wstring, SetChatMuteRequest::Choice>>
      m_Choices;
  std::unique_ptr<WINDOW, decltype(&delwin)> m_Win{nullptr, delwin};
  int m_AnchorRow = -1;
  int m_Index = 0;
};

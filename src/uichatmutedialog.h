// uichatmutedialog.h
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <utility>
#include <vector>

#include "protocol.h"
#include "uidialog.h"

class UiChatMuteDialog : public UiDialog {
public:
  UiChatMuteDialog(const UiDialogParams &p_Params, bool p_Muted);
  bool Run(SetChatMuteRequest::Choice &p_Choice);

private:
  void Draw();

  const std::vector<std::pair<std::wstring, SetChatMuteRequest::Choice>>
      m_Choices;
  int m_Index = 0;
};

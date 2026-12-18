// uichatmutedialog.h
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <cstdint>
#include <utility>
#include <vector>

#include "uidialog.h"

class UiChatMuteDialog : public UiDialog {
public:
  UiChatMuteDialog(const UiDialogParams &p_Params, bool p_Muted);
  bool Run(int32_t &p_DurationSeconds);

private:
  void Draw();

  const std::vector<std::pair<std::wstring, int32_t>> m_Choices;
  int m_Index = 0;
};

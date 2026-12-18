// uiskintonelistdialog.cpp
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uiskintonelistdialog.h"

#include "strutil.h"

UiSkinToneListDialog::UiSkinToneListDialog(const UiDialogParams &p_Params,
                                           EmojiSkinTone p_Tone)
    : UiListDialog(p_Params, false /*p_ShadeHidden*/), m_SelectedTone(p_Tone) {
  UpdateList();
}

UiSkinToneListDialog::~UiSkinToneListDialog() {}

EmojiSkinTone UiSkinToneListDialog::GetSelectedTone() { return m_SelectedTone; }

void UiSkinToneListDialog::OnSelect() {
  if (m_Tones.empty())
    return;

  m_SelectedTone = m_Tones[m_Index];
  m_Result = true;
  m_Running = false;
}

void UiSkinToneListDialog::OnBack() {}

bool UiSkinToneListDialog::OnTimer() { return false; }

void UiSkinToneListDialog::UpdateList() {
  EmojiSkinTone currentTone = m_SelectedTone;
  if (!m_Tones.empty() && (m_Index < static_cast<int>(m_Tones.size()))) {
    currentTone = m_Tones[m_Index];
  }

  m_Index = 0;
  m_Items.clear();
  m_Tones.clear();
  const std::string filter = StrUtil::ToFold(StrUtil::ToString(m_FilterStr));
  for (int tone = EmojiSkinToneNeutral; tone <= EmojiSkinToneDark; ++tone) {
    const EmojiSkinTone skinTone = static_cast<EmojiSkinTone>(tone);
    const std::string name = EmojiUtil::GetSkinToneName(skinTone);
    if (!filter.empty() &&
        (StrUtil::ToFold(name).find(filter) == std::string::npos))
      continue;

    const std::string emoji = EmojiUtil::ApplySkinTone("👋", skinTone);
    const std::string item = emoji + " " + name;
    m_Items.push_back(StrUtil::TrimPadWString(StrUtil::ToWString(item), m_W));
    m_Tones.push_back(skinTone);
    if (skinTone == currentTone) {
      m_Index = static_cast<int>(m_Tones.size()) - 1;
    }
  }
}

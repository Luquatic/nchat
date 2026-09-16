// uiskintonelistdialog.cpp
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uiskintonelistdialog.h"

#include "strutil.h"

UiSkinToneListDialog::UiSkinToneListDialog(const UiDialogParams& p_Params, EmojiSkinTone p_Tone)
  : UiListDialog(p_Params, false /*p_ShadeHidden*/)
  , m_SelectedTone(p_Tone)
{
  m_Index = static_cast<int>(m_SelectedTone);
  UpdateList();
}

UiSkinToneListDialog::~UiSkinToneListDialog()
{
}

EmojiSkinTone UiSkinToneListDialog::GetSelectedTone()
{
  return m_SelectedTone;
}

void UiSkinToneListDialog::OnSelect()
{
  m_SelectedTone = static_cast<EmojiSkinTone>(m_Index);
  m_Result = true;
  m_Running = false;
}

void UiSkinToneListDialog::OnBack()
{
}

bool UiSkinToneListDialog::OnTimer()
{
  return false;
}

void UiSkinToneListDialog::UpdateList()
{
  m_Items.clear();
  for (int tone = EmojiSkinToneNeutral; tone <= EmojiSkinToneDark; ++tone)
  {
    const EmojiSkinTone skinTone = static_cast<EmojiSkinTone>(tone);
    const std::string emoji = EmojiUtil::ApplySkinTone("👋", skinTone);
    const std::string item = emoji + " " + EmojiUtil::GetSkinToneName(skinTone);
    m_Items.push_back(StrUtil::TrimPadWString(StrUtil::ToWString(item), m_W));
  }
}

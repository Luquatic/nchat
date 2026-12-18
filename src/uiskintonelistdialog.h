// uiskintonelistdialog.h
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <vector>

#include "emojiutil.h"
#include "uilistdialog.h"

class UiSkinToneListDialog : public UiListDialog {
public:
  UiSkinToneListDialog(const UiDialogParams &p_Params, EmojiSkinTone p_Tone);
  virtual ~UiSkinToneListDialog();

  EmojiSkinTone GetSelectedTone();

protected:
  virtual void OnSelect();
  virtual void OnBack();
  virtual bool OnTimer();
  virtual void UpdateList();

private:
  std::vector<EmojiSkinTone> m_Tones;
  EmojiSkinTone m_SelectedTone = EmojiSkinToneNeutral;
};

// uihistoryview.h
//
// Copyright (c) 2019-2023 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <string>
#include <unordered_map>

#include "uiviewbase.h"

class UiHistoryView : public UiViewBase {
public:
  UiHistoryView(const UiViewParams &p_Params);
  virtual ~UiHistoryView();

  void Draw() override { Draw(true /*p_PresentImages*/); }
  void Draw(bool p_PresentImages);
  int GetHistoryShowCount();

private:
  std::string GetTimeString(int64_t p_TimeSent);

private:
  struct ImageData {
    std::string output;
    int cols = 0;
    int rows = 0;
  };

  WINDOW *m_PaddedWin = nullptr;
  int m_PaddedH = 0;
  int m_PaddedW = 0;
  int m_HistoryShowCount = 0;
  std::unordered_map<std::string, ImageData> m_ImageData;
};

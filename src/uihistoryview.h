// uihistoryview.h
//
// Copyright (c) 2019-2023 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <string>
#include <unordered_map>

#include "uimediacursor.h"
#include "uiviewbase.h"

class UiHistoryView : public UiViewBase
{
public:
  UiHistoryView(const UiViewParams& p_Params);
  virtual ~UiHistoryView();

  virtual void Draw();
  void SuspendMedia();
  void ResumeMedia();
  bool HasActiveMedia() const;
  int GetHistoryShowCount();

private:
  std::string GetTimeString(int64_t p_TimeSent);

private:
  struct ImageData
  {
    std::string output;
    int cols = 0;
    int rows = 0;
  };

  struct VideoData
  {
    std::string path;
    int cols = 0;
    int rows = 0;
    int pixelWidth = 0;
    int pixelHeight = 0;
  };

  struct VideoProcess
  {
    int processId = 0;
    std::string cacheKey;
    int x = 0;
    int y = 0;
    int pixelWidth = 0;
    int pixelHeight = 0;
    std::string socketPath;
    bool suspended = false;
  };

  WINDOW* m_PaddedWin = nullptr;
  int m_PaddedH = 0;
  int m_PaddedW = 0;
  int m_HistoryShowCount = 0;
  std::unordered_map<std::string, ImageData> m_ImageData;
  std::unordered_map<std::string, VideoData> m_VideoData;
  std::unordered_map<std::string, VideoProcess> m_VideoProcesses;
  UiMediaCursor m_MediaCursor;
};

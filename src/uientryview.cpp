// uientryview.cpp
//
// Copyright (c) 2019-2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uientryview.h"

#include <algorithm>

#include "strutil.h"
#include "termutil.h"
#include "uicolorconfig.h"
#include "uidrawutil.h"
#include "uimodel.h"

UiEntryView::UiEntryView(const UiViewParams &p_Params) : UiViewBase(p_Params) {}

void UiEntryView::Draw() {
  if (!m_Enabled)
    return;

  if (!m_Dirty) {
    wmove(m_Win, m_CursY, m_CursX);
    wnoutrefresh(m_Win);
    return;
  }

  m_Dirty = false;

  curs_set(0);

  std::wstring input = m_Model->GetEntryStrLocked();
  const int inputPos = m_Model->GetEntryPosLocked();
  std::wstring line;
  std::vector<std::wstring> lines;
  int cx = 0;
  int cy = 0;
  lines =
      StrUtil::WordWrap(input, m_W, false, false, false, 2, inputPos, cy, cx);

  // Vim visual selection: compute anchor screen coords + selection ordering
  bool selActive = m_Model->GetVimModeLocked() && m_Model->GetVimVisualLocked();
  int selStartY = 0, selStartX = 0, selEndY = 0, selEndX = 0;
  if (selActive) {
    int ax = 0, ay = 0;
    int anchorPos = m_Model->GetVimVisualAnchorLocked();
    int tcx = 0, tcy = 0;
    StrUtil::WordWrap(input, m_W, false, false, false, 2, anchorPos, tcy, tcx);
    ay = tcy;
    ax = tcx;
    // order anchor vs cursor in reading order; selection is inclusive of both
    // cells
    if ((ay < cy) || ((ay == cy) && (ax <= cx))) {
      selStartY = ay;
      selStartX = ax;
      selEndY = cy;
      selEndX = cx;
    } else {
      selStartY = cy;
      selStartX = cx;
      selEndY = ay;
      selEndX = ax;
    }
  }

  static int colorPair = UiColorConfig::GetColorPair("entry_color");
  static int attribute = UiColorConfig::GetAttribute("entry_attr");

  werase(m_Win);
  wbkgd(m_Win, attribute | colorPair | ' ');
  wattron(m_Win, attribute | colorPair);

  int yoffs = (cy < (m_H - 1)) ? 0 : (cy - (m_H - 1));

  for (int i = 0; i < m_H; ++i) {
    int lineIdx = i + yoffs;
    if (lineIdx < (int)lines.size()) {
      const std::wstring &wrappedLine = lines.at(lineIdx);
      line = wrappedLine;
      line.erase(std::remove(line.begin(), line.end(), EMOJI_PAD), line.end());
      UiDrawUtil::AddWStr(m_Win, i, 0, line, m_W);

      // Overdraw the selected span on this row with reverse video
      if (selActive && (lineIdx >= selStartY) && (lineIdx <= selEndY)) {
        const size_t start =
            (lineIdx == selStartY)
                ? StrUtil::GetClusterStart(wrappedLine, selStartX)
                : 0;
        const size_t end =
            (lineIdx == selEndY)
                ? StrUtil::GetClusterEnd(wrappedLine, StrUtil::GetClusterStart(
                                                          wrappedLine, selEndX))
                : wrappedLine.size();
        if (start < end) {
          std::wstring prefix = wrappedLine.substr(0, start);
          prefix.erase(std::remove(prefix.begin(), prefix.end(), EMOJI_PAD),
                       prefix.end());
          const int x = StrUtil::WStringWidth(prefix);
          std::wstring seg = wrappedLine.substr(start, end - start);
          seg.erase(std::remove(seg.begin(), seg.end(), EMOJI_PAD), seg.end());
          wattron(m_Win, attribute | colorPair | A_REVERSE);
          if (x < m_W)
            UiDrawUtil::AddWStr(m_Win, i, x, seg, m_W - x);
          wattroff(m_Win, A_REVERSE);
        }
      }
    }
  }

  wattroff(m_Win, attribute | colorPair);

  m_CursX = cx;
  if (TermUtil::GetProfile().enabled && (cy < (int)lines.size())) {
    // cursor column is the display width of the text before it
    std::wstring prefix = lines.at(cy).substr(0, cx);
    prefix.erase(std::remove(prefix.begin(), prefix.end(), EMOJI_PAD),
                 prefix.end());
    m_CursX = StrUtil::WStringWidth(prefix);
  }

  m_CursY = (cy - yoffs);

  wmove(m_Win, m_CursY, m_CursX);
  wnoutrefresh(m_Win);
}

// uichatnavigation.h
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <algorithm>
#include <climits>
#include <cwctype>
#include <string>
#include <utility>
#include <vector>

#include "protocol.h"
#include "strutil.h"

struct UiChatListItem {
  std::string profileId;
  std::string chatId;
  std::string name;
  std::string searchName;
  bool showMuteMarker = false;

  static bool IsWhatsAppMuteChat(const std::string &p_ProfileId,
                                 const std::string &p_ChatId) {
    if (StrUtil::GetProtocolName(p_ProfileId) != "WhatsAppMd")
      return false;

    const auto at = p_ChatId.find('@');
    if ((at == std::string::npos) || (at == 0))
      return false;

    const std::string server = p_ChatId.substr(at + 1);
    return (server == "s.whatsapp.net") || (server == "lid") ||
           (server == "g.us");
  }

  static UiChatListItem ForChat(const std::string &p_ProfileId,
                                const ChatInfo &p_Chat,
                                const std::string &p_Name, bool p_VimMode,
                                int64_t p_Now) {
    UiChatListItem item{p_ProfileId, p_Chat.id, p_Name, p_Name};
    item.showMuteMarker = p_VimMode &&
                          IsWhatsAppMuteChat(p_ProfileId, p_Chat.id) &&
                          p_Chat.IsMuteActive(p_Now);
    return item;
  }

  std::wstring DisplayName(int p_Width, bool p_EmojiEnabled,
                           bool p_Pinned) const {
    std::wstring label =
        StrUtil::ToWString(p_EmojiEnabled ? name : StrUtil::Textize(name));
    if (showMuteMarker && (p_Width > 0)) {
      static const std::wstring marker = L"";
      const int nameWidth = p_Width - StrUtil::WStringWidth(marker) - 1;
      label = (nameWidth > 0)
                  ? StrUtil::TrimWString(label, nameWidth) + L" " + marker
                  : marker;
    }
    if (p_Pinned)
      label += L" *";
    return StrUtil::TrimPadWString(label, p_Width);
  }
};

namespace UiChatFilter {
inline std::wstring Fold(const std::wstring &p_Text) {
  return StrUtil::ToWString(StrUtil::ToFold(StrUtil::ToString(p_Text)));
}

inline int ScoreFolded(const std::wstring &p_Name,
                       const std::wstring &p_Query) {
  if (p_Query.empty())
    return 0;
  if (p_Name.empty() || (p_Query.size() > p_Name.size()))
    return INT_MIN;

  const int missing = INT_MIN / 2;
  std::vector<int> previous(p_Name.size(), missing);
  std::vector<int> current(p_Name.size(), missing);

  for (size_t queryIndex = 0; queryIndex < p_Query.size(); ++queryIndex) {
    std::fill(current.begin(), current.end(), missing);
    int bestGapped = missing;
    for (size_t nameIndex = 0; nameIndex < p_Name.size(); ++nameIndex) {
      if ((nameIndex >= 2) && (previous[nameIndex - 2] != missing)) {
        bestGapped = std::max(bestGapped, previous[nameIndex - 2] +
                                              (5 * (int)(nameIndex - 2)));
      }
      if (p_Name[nameIndex] != p_Query[queryIndex])
        continue;

      const bool boundary =
          (nameIndex == 0) || !iswalnum(p_Name[nameIndex - 1]);
      const int characterScore = 100 + (boundary ? 60 : 0) - (int)nameIndex;
      if (queryIndex == 0) {
        current[nameIndex] = characterScore;
        continue;
      }

      int sequenceScore = missing;
      if ((nameIndex > 0) && (previous[nameIndex - 1] != missing)) {
        sequenceScore = previous[nameIndex - 1] + 80;
      }
      if (bestGapped != missing) {
        sequenceScore =
            std::max(sequenceScore, bestGapped - (5 * ((int)nameIndex - 1)));
      }
      if (sequenceScore != missing)
        current[nameIndex] = sequenceScore + characterScore;
    }
    previous.swap(current);
  }

  const int score = *std::max_element(previous.begin(), previous.end());
  return (score == missing) ? INT_MIN : score;
}

inline int Score(const std::wstring &p_Name, const std::wstring &p_Query) {
  return ScoreFolded(Fold(p_Name), Fold(p_Query));
}

inline std::vector<UiChatListItem>
Rank(const std::vector<UiChatListItem> &p_Items, const std::wstring &p_Query) {
  if (p_Query.empty())
    return p_Items;

  const std::wstring query = Fold(p_Query);
  std::vector<std::pair<int, UiChatListItem>> scored;
  for (const UiChatListItem &item : p_Items) {
    const std::string &searchName =
        item.searchName.empty() ? item.name : item.searchName;
    const int score = ScoreFolded(Fold(StrUtil::ToWString(searchName)), query);
    if (score != INT_MIN) {
      scored.push_back(std::make_pair(score, item));
    }
  }

  std::stable_sort(scored.begin(), scored.end(),
                   [](const std::pair<int, UiChatListItem> &p_Lhs,
                      const std::pair<int, UiChatListItem> &p_Rhs) {
                     return p_Lhs.first > p_Rhs.first;
                   });

  std::vector<UiChatListItem> ranked;
  ranked.reserve(scored.size());
  for (const auto &scoreItem : scored) {
    ranked.push_back(scoreItem.second);
  }
  return ranked;
}
} // namespace UiChatFilter

class UiChatNavigation {
public:
  static int ClampIndex(size_t p_Count, int p_Index) {
    if (p_Count == 0)
      return -1;
    return std::max(0, std::min(p_Index, (int)p_Count - 1));
  }

  void Focus(const std::vector<UiChatListItem> &p_Items,
             const std::string &p_ProfileId, const std::string &p_ChatId) {
    m_Focused = true;
    m_Filtering = false;
    m_Query.clear();
    m_HasCandidate = false;
    Reconcile(p_Items, p_ProfileId, p_ChatId);
  }

  void Cancel() {
    m_Focused = false;
    m_Filtering = false;
    m_Query.clear();
    m_HasCandidate = false;
    m_Candidate = UiChatListItem();
    m_VisibleItems.clear();
  }

  void BeginFilter() {
    if (m_Focused)
      m_Filtering = true;
  }

  void EndFilter() { m_Filtering = false; }

  void Escape(const std::vector<UiChatListItem> &p_Items,
              const std::string &p_ProfileId, const std::string &p_ChatId) {
    if (m_Filtering) {
      m_Filtering = false;
    } else if (!m_Query.empty()) {
      ClearFilter(p_Items, p_ProfileId, p_ChatId);
    } else {
      Cancel();
    }
  }

  void AppendFilter(const std::vector<UiChatListItem> &p_Items,
                    const std::string &p_ProfileId, const std::string &p_ChatId,
                    wchar_t p_Character) {
    AppendFilter(p_Items, p_ProfileId, p_ChatId, std::wstring(1, p_Character));
  }

  void AppendFilter(const std::vector<UiChatListItem> &p_Items,
                    const std::string &p_ProfileId, const std::string &p_ChatId,
                    const std::wstring &p_Text) {
    m_Query += p_Text;
    Reconcile(p_Items, p_ProfileId, p_ChatId);
  }

  void BackspaceFilter(const std::vector<UiChatListItem> &p_Items,
                       const std::string &p_ProfileId,
                       const std::string &p_ChatId) {
    if (!m_Query.empty())
      m_Query.pop_back();
    Reconcile(p_Items, p_ProfileId, p_ChatId);
  }

  void ClearFilter(const std::vector<UiChatListItem> &p_Items,
                   const std::string &p_ProfileId,
                   const std::string &p_ChatId) {
    m_Query.clear();
    Reconcile(p_Items, p_ProfileId, p_ChatId);
  }

  void Move(const std::vector<UiChatListItem> &p_Items,
            const std::string &p_ProfileId, const std::string &p_ChatId,
            int p_Offset) {
    Reconcile(p_Items, p_ProfileId, p_ChatId);
    if (!m_HasCandidate || m_VisibleItems.empty())
      return;

    int index = Find(m_VisibleItems, m_Candidate.profileId, m_Candidate.chatId);
    index =
        std::max(0, std::min(index + p_Offset, (int)m_VisibleItems.size() - 1));
    m_Candidate = m_VisibleItems[index];
  }

  void First(const std::vector<UiChatListItem> &p_Items,
             const std::string &p_ProfileId, const std::string &p_ChatId) {
    Reconcile(p_Items, p_ProfileId, p_ChatId);
    if (!m_VisibleItems.empty())
      m_Candidate = m_VisibleItems.front();
  }

  void Last(const std::vector<UiChatListItem> &p_Items,
            const std::string &p_ProfileId, const std::string &p_ChatId) {
    Reconcile(p_Items, p_ProfileId, p_ChatId);
    if (!m_VisibleItems.empty())
      m_Candidate = m_VisibleItems.back();
  }

  void Reconcile(const std::vector<UiChatListItem> &p_Items,
                 const std::string &p_ProfileId, const std::string &p_ChatId) {
    m_VisibleItems = UiChatFilter::Rank(p_Items, m_Query);
    if (m_VisibleItems.empty()) {
      m_HasCandidate = false;
      m_Candidate = UiChatListItem();
      return;
    }

    int index = m_HasCandidate ? Find(m_VisibleItems, m_Candidate.profileId,
                                      m_Candidate.chatId)
                               : -1;
    if (index < 0)
      index = Find(m_VisibleItems, p_ProfileId, p_ChatId);
    if (index < 0)
      index = 0;
    m_Candidate = m_VisibleItems[index];
    m_HasCandidate = true;
  }

  const std::vector<UiChatListItem> &GetVisibleItems() const {
    return m_VisibleItems;
  }

  bool IsFocused() const { return m_Focused; }
  bool IsFiltering() const { return m_Filtering; }
  bool HasCandidate() const { return m_HasCandidate; }
  const UiChatListItem &GetCandidate() const { return m_Candidate; }
  const std::wstring &GetQuery() const { return m_Query; }

private:
  static int Find(const std::vector<UiChatListItem> &p_Items,
                  const std::string &p_ProfileId, const std::string &p_ChatId) {
    for (size_t i = 0; i < p_Items.size(); ++i) {
      if ((p_Items[i].profileId == p_ProfileId) &&
          (p_Items[i].chatId == p_ChatId)) {
        return (int)i;
      }
    }
    return -1;
  }

private:
  bool m_Focused = false;
  bool m_Filtering = false;
  bool m_HasCandidate = false;
  UiChatListItem m_Candidate;
  std::wstring m_Query;
  std::vector<UiChatListItem> m_VisibleItems;
};

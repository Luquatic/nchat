// uivimedit.h
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <algorithm>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

struct UiVimSelectionRange {
  bool valid = false;
  int first = 0;
  int last = 0;
};

inline UiVimSelectionRange UiVimWholeBufferRange(const std::wstring &p_Text) {
  UiVimSelectionRange range;
  if (!p_Text.empty()) {
    range.valid = true;
    range.last = (int)p_Text.size() - 1;
  }
  return range;
}

inline std::wstring UiVimClipboardText(const std::wstring &p_Text,
                                       wchar_t p_Pad) {
  std::wstring text = p_Text;
  text.erase(std::remove(text.begin(), text.end(), p_Pad), text.end());
  return text;
}

class UiVimEditHistory {
public:
  void Begin(const std::string &p_ProfileId, const std::string &p_ChatId,
             const std::wstring &p_Text, int p_Pos) {
    auto &active = m_Active[p_ProfileId];
    if (active.count(p_ChatId) == 0) {
      active[p_ChatId] = {p_Text, p_Pos};
    }
  }

  void Commit(const std::string &p_ProfileId, const std::string &p_ChatId,
              const std::wstring &p_Text) {
    auto profileIt = m_Active.find(p_ProfileId);
    if (profileIt == m_Active.end())
      return;
    auto activeIt = profileIt->second.find(p_ChatId);
    if (activeIt == profileIt->second.end())
      return;

    const Snapshot snapshot = activeIt->second;
    profileIt->second.erase(activeIt);
    if (profileIt->second.empty())
      m_Active.erase(profileIt);
    if (snapshot.text == p_Text)
      return;

    auto &history = m_History[p_ProfileId][p_ChatId];
    history.push_back(snapshot);
    if (history.size() > 100) {
      history.erase(history.begin());
    }
  }

  bool Undo(const std::string &p_ProfileId, const std::string &p_ChatId,
            std::wstring &p_Text, int &p_Pos) {
    auto profileIt = m_History.find(p_ProfileId);
    if (profileIt == m_History.end())
      return false;
    auto historyIt = profileIt->second.find(p_ChatId);
    if ((historyIt == profileIt->second.end()) || historyIt->second.empty())
      return false;

    const Snapshot snapshot = historyIt->second.back();
    historyIt->second.pop_back();
    p_Text = snapshot.text;
    p_Pos = snapshot.pos;
    return true;
  }

  void Reset(const std::string &p_ProfileId, const std::string &p_ChatId) {
    auto historyProfileIt = m_History.find(p_ProfileId);
    if (historyProfileIt != m_History.end()) {
      historyProfileIt->second.erase(p_ChatId);
      if (historyProfileIt->second.empty())
        m_History.erase(historyProfileIt);
    }

    auto activeProfileIt = m_Active.find(p_ProfileId);
    if (activeProfileIt != m_Active.end()) {
      activeProfileIt->second.erase(p_ChatId);
      if (activeProfileIt->second.empty())
        m_Active.erase(activeProfileIt);
    }
  }

  void Move(const std::string &p_ProfileId, const std::string &p_FromChatId,
            const std::string &p_ToChatId) {
    if (p_FromChatId == p_ToChatId) {
      return;
    }

    auto historyProfileIt = m_History.find(p_ProfileId);
    if (historyProfileIt != m_History.end()) {
      std::vector<Snapshot> source;
      auto historyIt = historyProfileIt->second.find(p_FromChatId);
      if (historyIt != historyProfileIt->second.end()) {
        source = std::move(historyIt->second);
        historyProfileIt->second.erase(historyIt);
      }
      historyProfileIt->second.erase(p_ToChatId);
      if (!source.empty()) {
        historyProfileIt->second.emplace(p_ToChatId, std::move(source));
      }
    }

    auto activeProfileIt = m_Active.find(p_ProfileId);
    if (activeProfileIt != m_Active.end()) {
      Snapshot source;
      bool hasSource = false;
      auto activeIt = activeProfileIt->second.find(p_FromChatId);
      if (activeIt != activeProfileIt->second.end()) {
        source = std::move(activeIt->second);
        hasSource = true;
        activeProfileIt->second.erase(activeIt);
      }
      activeProfileIt->second.erase(p_ToChatId);
      if (hasSource) {
        activeProfileIt->second.emplace(p_ToChatId, std::move(source));
      }
    }
  }

private:
  struct Snapshot {
    std::wstring text;
    int pos = 0;
  };

  std::unordered_map<std::string,
                     std::unordered_map<std::string, std::vector<Snapshot>>>
      m_History;
  std::unordered_map<std::string, std::unordered_map<std::string, Snapshot>>
      m_Active;
};

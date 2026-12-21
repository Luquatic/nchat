// uichathistory.h
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <map>
#include <unordered_map>
#include <unordered_set>

#include "protocol.h"

class UiChatHistory {
public:
  enum class ViewportAnchor { FollowLive, KeepMessage };

  struct VisibleEntry {
    const ChatMessage *message = nullptr;
    bool selected = false;
  };

  struct Request {
    std::string fromId;
    int limit = 0;
  };

  bool Empty() const;
  void SelectViewport();
  void SelectOlder(int p_VisibleCount);
  bool SelectNewer();
  bool PageOlder(int p_VisibleCount);
  bool PageNewer();
  bool GoToOldest();
  void ResetViewport();
  void GoToNewest();
  bool PositionOn(const std::string &p_Id);
  // For a nonempty response, returns whether the caller should request another
  // Home batch.
  bool AdvanceHomeFetch(int p_ReceivedCount);
  Request RequestOlder(int p_HistoryLines, bool p_SelectionActive,
                       bool p_HomeFetchAll);
  Request RequestHomeCache();
  const std::string &OldestSequenceId() const;
  const ChatMessage *SelectedMessage() const;
  const ChatMessage *NewestMessage() const;
  const ChatMessage *FindMessage(const std::string &p_Id) const;
  const ChatMessage *MessageForCompose(int p_Index, bool p_FromSelection) const;
  int GetSelectionViewportOffset() const;
  void IncludeNewerSelection();
  void ShiftViewportForSelection(int p_Shift);
  VisibleEntry VisibleMessage(int p_Index, bool p_SelectionActive) const;
  // Newly inserted messages in input order; the pointers borrow from
  // p_Messages.
  std::vector<const ChatMessage *>
  Update(const std::vector<ChatMessage> &p_Messages, bool p_Sequence,
         bool p_SelectionActive = false,
         ViewportAnchor p_Anchor = ViewportAnchor::FollowLive);
  void Delete(const std::string &p_Id);
  void SetRead(const std::string &p_Id, bool p_IsRead);
  void SetPinned(const std::string &p_Id, bool p_IsPinned);
  void SetFileInfo(const std::string &p_Id, const std::string &p_FileInfo);
  void SetReactions(const std::string &p_Id, const Reactions &p_Reactions);

private:
  const ChatMessage *MessageAt(int p_Offset) const;
  int FindOffset(const std::string &p_Id) const;

  std::vector<std::string> m_Order;
  std::unordered_map<std::string, ChatMessage> m_Messages;
  int m_Viewport = 0;
  int m_Selection = 0;
  std::vector<int> m_PageReturns;
  std::unordered_set<std::string> m_SequenceIds;
  std::string m_OldestSequenceId;
  int64_t m_OldestSequenceTime = 0;
  std::unordered_set<std::string> m_RequestedFromIds;
  bool m_HomeCacheRequested = false;
};

class UiChatHistories {
public:
  UiChatHistory &Get(const std::string &p_ProfileId,
                     const std::string &p_ChatId);
  UiChatHistory *Find(const std::string &p_ProfileId,
                      const std::string &p_ChatId);
  bool Reset(const std::string &p_ProfileId, const std::string &p_ChatId);

private:
  std::map<std::pair<std::string, std::string>, UiChatHistory> m_Histories;
};

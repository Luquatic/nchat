// uichathistory.cpp
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uichathistory.h"

#include <algorithm>
#include <limits>

namespace {
constexpr int HomeBatchSize = 8;
}

bool UiChatHistory::Empty() const { return m_Order.empty(); }

void UiChatHistory::SelectViewport() { m_Selection = m_Viewport; }

void UiChatHistory::SelectOlder(int p_VisibleCount) {
  if (Empty())
    return;

  m_Selection = std::min(m_Selection + 1, (int)m_Order.size() - 1);
  const int visibleCount = std::max(p_VisibleCount, 1);
  if ((m_Selection - m_Viewport) >= visibleCount) {
    ShiftViewportForSelection(1);
  }
}

bool UiChatHistory::SelectNewer() {
  if ((m_Selection == 0) && (m_Viewport == 0))
    return false;

  m_Selection = std::max(m_Selection - 1, 0);
  IncludeNewerSelection();
  return true;
}

bool UiChatHistory::PageOlder(int p_VisibleCount) {
  const int shift =
      std::min(p_VisibleCount, (int)m_Order.size() - m_Viewport - 1);
  if (shift <= 0)
    return false;

  m_PageReturns.push_back(shift);
  m_Viewport += shift;
  return true;
}

bool UiChatHistory::PageNewer() {
  int shift = m_Viewport;
  if (!m_PageReturns.empty()) {
    shift = m_PageReturns.back();
    m_PageReturns.pop_back();
  }
  if (shift == 0)
    return false;

  m_Viewport = std::max(m_Viewport - shift, 0);
  return true;
}

bool UiChatHistory::GoToOldest() {
  const int shift = (int)m_Order.size() - m_Viewport - 1;
  if (shift <= 0)
    return false;

  // Home has always returned one message at a time when followed by Page Down.
  m_PageReturns.insert(m_PageReturns.end(), shift, 1);
  m_Viewport += shift;
  return true;
}

void UiChatHistory::ResetViewport() { m_Viewport = 0; }

void UiChatHistory::GoToNewest() {
  ResetViewport();
  m_PageReturns.clear();
}

bool UiChatHistory::PositionOn(const std::string &p_Id) {
  const int position = FindOffset(p_Id);
  if (position < 0)
    return false;

  if (position > m_Viewport)
    m_PageReturns.push_back(position - m_Viewport);
  m_Viewport = m_Selection = position;
  return true;
}

bool UiChatHistory::AdvanceHomeFetch(int p_ReceivedCount) {
  if ((p_ReceivedCount == 1) && ((m_Order.size() % HomeBatchSize) != 0))
    return false;

  GoToOldest();
  return true;
}

UiChatHistory::Request UiChatHistory::RequestOlder(int p_HistoryLines,
                                                   bool p_SelectionActive,
                                                   bool p_HomeFetchAll) {
  // Non-sequential lookups may populate the view without advancing the paging
  // cursor.
  const int loaded =
      m_OldestSequenceId.empty() ? 0 : FindOffset(m_OldestSequenceId) + 1;
  const int position =
      p_SelectionActive ? std::max(m_Viewport, m_Selection) : m_Viewport;
  const int ahead =
      p_HomeFetchAll ? HomeBatchSize : (((p_HistoryLines * 2) / 3) + 1);
  const int limit = position + 1 + ahead - loaded;
  if (limit <= 0)
    return {};

  const std::string fromId =
      m_RequestedFromIds.empty() ? "" : m_OldestSequenceId;
  if (!m_RequestedFromIds.insert(fromId).second)
    return {};

  return {fromId, limit};
}

UiChatHistory::Request UiChatHistory::RequestHomeCache() {
  if (m_HomeCacheRequested)
    return {};

  m_HomeCacheRequested = true;
  return {Empty() ? "" : m_Order.front(), std::numeric_limits<int>::max()};
}

const std::string &UiChatHistory::OldestSequenceId() const {
  return m_OldestSequenceId;
}

const ChatMessage *UiChatHistory::SelectedMessage() const {
  return MessageAt(m_Selection);
}

const ChatMessage *UiChatHistory::NewestMessage() const { return MessageAt(0); }

const ChatMessage *UiChatHistory::FindMessage(const std::string &p_Id) const {
  const auto it = m_Messages.find(p_Id);
  return (it == m_Messages.end()) ? nullptr : &it->second;
}

const ChatMessage *
UiChatHistory::MessageForCompose(int p_Index, bool p_FromSelection) const {
  return MessageAt(p_Index + (p_FromSelection ? m_Selection : 0));
}

int UiChatHistory::GetSelectionViewportOffset() const {
  return m_Selection - m_Viewport;
}

void UiChatHistory::IncludeNewerSelection() {
  const int offset = GetSelectionViewportOffset();
  if (offset < 0)
    ShiftViewportForSelection(offset);
}

void UiChatHistory::ShiftViewportForSelection(int p_Shift) {
  m_Viewport += p_Shift;
  m_PageReturns.clear();
}

UiChatHistory::VisibleEntry
UiChatHistory::VisibleMessage(int p_Index, bool p_SelectionActive) const {
  const int offset = m_Viewport + p_Index;
  const ChatMessage *message = MessageAt(offset);
  return {message, message && p_SelectionActive && (offset == m_Selection)};
}

const ChatMessage *UiChatHistory::MessageAt(int p_Offset) const {
  if ((p_Offset < 0) || (p_Offset >= (int)m_Order.size()))
    return nullptr;

  return &m_Messages.at(m_Order[p_Offset]);
}

int UiChatHistory::FindOffset(const std::string &p_Id) const {
  const auto it = std::find(m_Order.begin(), m_Order.end(), p_Id);
  return (it == m_Order.end()) ? -1 : std::distance(m_Order.begin(), it);
}

std::vector<const ChatMessage *>
UiChatHistory::Update(const std::vector<ChatMessage> &p_Messages,
                      bool p_Sequence, bool p_SelectionActive,
                      ViewportAnchor p_Anchor) {
  if (p_Messages.empty())
    return {};

  // Offset zero follows the live conversation unless the caller explicitly
  // anchors it.
  const bool keepAnchor =
      (m_Viewport > 0) || (p_Anchor == ViewportAnchor::KeepMessage);
  const ChatMessage *anchor = keepAnchor ? MessageAt(m_Viewport) : nullptr;
  const ChatMessage *selected = p_SelectionActive ? SelectedMessage() : nullptr;
  std::vector<const ChatMessage *> inserted;
  for (const ChatMessage &message : p_Messages) {
    auto result = m_Messages.emplace(message.id, message);
    if (result.second) {
      m_Order.push_back(message.id);
      inserted.push_back(&message);
    } else {
      result.first->second = message;
    }

    if (p_Sequence) {
      m_SequenceIds.insert(message.id);
      if (m_OldestSequenceId.empty() ||
          (message.timeSent < m_OldestSequenceTime)) {
        m_OldestSequenceTime = message.timeSent;
        m_OldestSequenceId = message.id;
      }
    }
  }
  std::sort(m_Order.begin(), m_Order.end(),
            [&](const std::string &p_Left, const std::string &p_Right) {
              return m_Messages.at(p_Left).timeSent >
                     m_Messages.at(p_Right).timeSent;
            });

  if (anchor)
    m_Viewport = FindOffset(anchor->id);
  if (selected)
    m_Selection = FindOffset(selected->id);
  return inserted;
}

void UiChatHistory::Delete(const std::string &p_Id) {
  const int position = FindOffset(p_Id);
  if (position >= 0) {
    const bool deletedSequenceBoundary = (p_Id == m_OldestSequenceId);
    m_Order.erase(m_Order.begin() + position);
    m_SequenceIds.erase(p_Id);
    m_RequestedFromIds.erase(p_Id);
    m_Messages.erase(p_Id);
    if (position < m_Viewport)
      --m_Viewport;
    if (position < m_Selection)
      --m_Selection;
    const int last = std::max((int)m_Order.size() - 1, 0);
    m_Viewport = std::min(m_Viewport, last);
    m_Selection = std::min(m_Selection, last);

    if (deletedSequenceBoundary) {
      const auto oldest =
          std::find_if(m_Order.rbegin(), m_Order.rend(),
                       [&](const std::string &p_MessageId) {
                         return m_SequenceIds.count(p_MessageId) != 0;
                       });
      m_OldestSequenceId = (oldest == m_Order.rend()) ? "" : *oldest;
      m_OldestSequenceTime = m_OldestSequenceId.empty()
                                 ? 0
                                 : m_Messages.at(m_OldestSequenceId).timeSent;
      // The replacement cursor (or the live edge) may have supplied the deleted
      // message.
      m_RequestedFromIds.erase(m_OldestSequenceId);
    }
  }
  m_PageReturns.clear();
}

void UiChatHistory::SetRead(const std::string &p_Id, bool p_IsRead) {
  const auto it = m_Messages.find(p_Id);
  if (it != m_Messages.end())
    it->second.isRead = p_IsRead;
}

void UiChatHistory::SetPinned(const std::string &p_Id, bool p_IsPinned) {
  const auto it = m_Messages.find(p_Id);
  if (it != m_Messages.end())
    it->second.isPinned = p_IsPinned;
}

void UiChatHistory::SetFileInfo(const std::string &p_Id,
                                const std::string &p_FileInfo) {
  const auto it = m_Messages.find(p_Id);
  if (it != m_Messages.end())
    it->second.fileInfo = p_FileInfo;
}

void UiChatHistory::SetReactions(const std::string &p_Id,
                                 const Reactions &p_Reactions) {
  const auto it = m_Messages.find(p_Id);
  if (it != m_Messages.end())
    it->second.reactions = p_Reactions;
}

UiChatHistory &UiChatHistories::Get(const std::string &p_ProfileId,
                                    const std::string &p_ChatId) {
  return m_Histories[{p_ProfileId, p_ChatId}];
}

UiChatHistory *UiChatHistories::Find(const std::string &p_ProfileId,
                                     const std::string &p_ChatId) {
  const auto it = m_Histories.find({p_ProfileId, p_ChatId});
  return (it == m_Histories.end()) ? nullptr : &it->second;
}

bool UiChatHistories::Reset(const std::string &p_ProfileId,
                            const std::string &p_ChatId) {
  return m_Histories.erase({p_ProfileId, p_ChatId}) > 0;
}

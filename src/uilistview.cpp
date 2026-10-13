// uilistview.cpp
//
// Copyright (c) 2019-2025 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uilistview.h"

#include "strutil.h"
#include "uicolorconfig.h"
#include "uiconfig.h"
#include "uimodel.h"

UiListView::UiListView(const UiViewParams& p_Params)
  : UiViewBase(p_Params)
{
  if (m_Enabled)
  {
    int paddedY = m_Y + 1;
    int paddedX = m_X + 1;
    m_PaddedH = m_H - 2;
    m_PaddedW = m_W - 2;
    m_PaddedWin = newwin(m_PaddedH, m_PaddedW, paddedY, paddedX);
    if (m_PaddedWin == nullptr)
    {
      delwin(m_Win);
      m_Win = nullptr;
      m_Enabled = false;
      return;
    }

    static int colorPair = UiColorConfig::GetColorPair("list_color");
    static int attribute = UiColorConfig::GetAttribute("list_attr");

    werase(m_Win);
    wbkgd(m_Win, attribute | colorPair | ' ');
    wrefresh(m_Win);
  }
}

UiListView::~UiListView()
{
  if (m_PaddedWin != nullptr)
  {
    delwin(m_PaddedWin);
    m_PaddedWin = nullptr;
  }
}

void UiListView::Draw()
{
  if (!m_Enabled || !m_Dirty) return;
  m_Dirty = false;

  curs_set(0);

  static int colorPair = UiColorConfig::GetColorPair("list_color");
  static int attribute = UiColorConfig::GetAttribute("list_attr");
  static int attributeSelected = UiColorConfig::GetAttribute("list_attr_selected");
  static int colorPairUnread = UiColorConfig::GetColorPair("list_color_unread");

  const bool navigationFocused = m_Model->GetChatNavigationFocusedLocked();
  const bool filtering = m_Model->GetChatNavigationFilteringLocked();
  const std::pair<std::string, std::string>& currentChat = m_Model->GetCurrentChatLocked();
  const UiChatListItem candidate = navigationFocused ?
    m_Model->GetChatNavigationCandidateLocked() : UiChatListItem();
  std::vector<UiChatListItem> chatItems;
  if (navigationFocused)
  {
    chatItems = m_Model->GetChatNavigationVisibleItemsLocked();
  }
  else
  {
    const std::vector<std::pair<std::string, std::string>>& chatVec = m_Model->GetChatVecLocked();
    for (const auto& chatPair : chatVec)
    {
      const std::string name = m_Model->GetContactListNameLocked(chatPair.first, chatPair.second,
                                                                 true /*p_AllowId*/, true /*p_AllowAlias*/);
      chatItems.push_back(UiChatListItem{ chatPair.first, chatPair.second, name, name });
    }
  }

  const bool emojiEnabled = m_Model->GetEmojiEnabledLocked();
  std::vector<std::string> names;
  std::vector<bool> unreads;
  int selectedIndex = -1;
  for (size_t i = 0; i < chatItems.size(); ++i)
  {
    const UiChatListItem& item = chatItems[i];
    std::string name = item.name;
    const bool active = (item.profileId == currentChat.first) && (item.chatId == currentChat.second);
    const bool selected = navigationFocused ?
      ((item.profileId == candidate.profileId) && (item.chatId == candidate.chatId)) : active;
    if (selected) selectedIndex = (int)i;
    if (navigationFocused) name = std::string(active ? "> " : "  ") + name;
    if (m_Model->GetChatIsPinnedLocked(item.profileId, item.chatId))
    {
      name += " *";
    }
    bool isUnread = m_Model->GetChatIsUnreadLocked(item.profileId, item.chatId);
    names.push_back(name);
    unreads.push_back(isUnread);
  }

  werase(m_Win);
  wbkgd(m_Win, attribute | colorPair | ' ');
  if (navigationFocused)
  {
    const int contextWidth = std::max(m_W - 1, 0);
    const std::wstring prefix = filtering ? L" FILTER /" : L" LIST ";
    std::wstring context;
    if (filtering && (contextWidth < (StrUtil::WStringWidth(prefix) + 1)))
    {
      context = (contextWidth == 1) ? L"_" : L"/_";
    }
    else
    {
      std::wstring query = m_Model->GetChatNavigationQueryLocked();
      const int queryWidth = std::max(contextWidth - StrUtil::WStringWidth(prefix) - (filtering ? 1 : 0), 0);
      while (!query.empty() && (StrUtil::WStringWidth(query) > queryWidth)) query.erase(0, 1);
      context = prefix + query + (filtering ? L"_" : L"");
    }
    context = StrUtil::TrimPadWString(context, contextWidth);
    mvwaddnwstr(m_Win, 0, 0, context.c_str(), context.size());
  }
  wrefresh(m_Win);

  werase(m_PaddedWin);
  wbkgd(m_PaddedWin, attribute | colorPair | ' ');
  wattron(m_PaddedWin, attribute | colorPair);

  if (!names.empty())
  {
    int height = m_PaddedH;
    int count = names.size();
    int index = std::max(0, selectedIndex);
    int offset = std::min(std::max(0, index - ((height - 1) / 2)), std::max(0, count - height));
    int last = std::min((height + offset), count);
    for (int i = offset; i < last; ++i)
    {
      if (i == index)
      {
        wattroff(m_PaddedWin, attribute);
        wattron(m_PaddedWin, attributeSelected);
      }

      int y = i - offset;
      std::string name = names[i];
      if (!emojiEnabled)
      {
        name = StrUtil::Textize(name);
      }

      std::wstring wname = StrUtil::ToWString(name).substr(0, m_PaddedW);
      wname = StrUtil::TrimPadWString(wname, m_PaddedW);

      if (unreads[i])
      {
        wattron(m_PaddedWin, colorPairUnread);
      }

      mvwaddnwstr(m_PaddedWin, y, 0, wname.c_str(), wname.size());

      if (unreads[i])
      {
        static const std::string unreadIndicator = " " + UiConfig::GetStr("unread_indicator");
        static const std::wstring wunread = StrUtil::ToWString(unreadIndicator);
        mvwaddnwstr(m_PaddedWin, y, (m_PaddedW - StrUtil::WStringWidth(wunread)), wunread.c_str(), wunread.size());

        wattron(m_PaddedWin, colorPair);
      }

      if (i == index)
      {
        wattroff(m_PaddedWin, attributeSelected);
        wattron(m_PaddedWin, attribute);
      }
    }
  }
  else if (navigationFocused)
  {
    const std::wstring emptyText = m_Model->GetChatNavigationQueryLocked().empty() ?
      L"No chats" : L"No matches";
    mvwaddnwstr(m_PaddedWin, 0, 0, emptyText.c_str(), std::min((int)emptyText.size(), m_PaddedW));
  }

  wattroff(m_PaddedWin, attribute | colorPair);
  wrefresh(m_PaddedWin);
}

// uilistview.cpp
//
// Copyright (c) 2019-2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uilistview.h"

#include "strutil.h"
#include "uicolorconfig.h"
#include "uiconfig.h"
#include "uidrawutil.h"
#include "uimodel.h"

UiListView::UiListView(const UiViewParams &p_Params) : UiViewBase(p_Params) {
    if (m_Enabled) {
        int paddedY = m_Y + 1;
        int paddedX = m_X + 1;
        m_PaddedH = m_H - 2;
        m_PaddedW = m_W - 2;
        m_PaddedWin = newwin(m_PaddedH, m_PaddedW, paddedY, paddedX);

        if (m_PaddedWin == nullptr) {
            delwin(m_Win);
            m_Win = nullptr;
            m_Enabled = false;
            return;
        }

        static int colorPair = UiColorConfig::GetColorPair("list_color");
        static int attribute = UiColorConfig::GetAttribute("list_attr");

        werase(m_Win);
        wbkgd(m_Win, attribute | colorPair | ' ');
        wnoutrefresh(m_Win);
    }
}

UiListView::~UiListView() {
    if (m_PaddedWin != nullptr) {
        delwin(m_PaddedWin);
        m_PaddedWin = nullptr;
    }
}

void UiListView::Draw() {
    if (!m_Enabled || !m_Dirty)
        return;
    m_Dirty = false;
    m_CandidateScreenRow = -1;

    curs_set(0);

    static int colorPair = UiColorConfig::GetColorPair("list_color");
    static int attribute = UiColorConfig::GetAttribute("list_attr");
    static int attributeSelected = UiColorConfig::GetAttribute("list_attr_selected");
    static int colorPairUnread = UiColorConfig::GetColorPair("list_color_unread");
    static bool hasColorSelected = UiColorConfig::HasColor("list_color_selected");
    static int colorPairSelected = hasColorSelected ? UiColorConfig::GetColorPair("list_color_selected") : colorPair;

    const bool navigationFocused = m_Model->GetChatNavigationFocusedLocked();
    const bool filtering = m_Model->GetChatNavigationFilteringLocked();
    const std::pair<std::string, std::string> &currentChat = m_Model->GetCurrentChatLocked();
    const UiChatListItem candidate = navigationFocused ? m_Model->GetChatNavigationCandidateLocked() : UiChatListItem();
    std::vector<UiChatListItem> chatItems;
    if (navigationFocused) {
        chatItems = m_Model->GetChatNavigationVisibleItemsLocked();
    } else {
        chatItems = m_Model->GetChatListItemsLocked();
    }

    const bool emojiEnabled = m_Model->GetEmojiEnabledLocked();
    std::vector<bool> unreads;
    int activeIndex = -1;
    int candidateIndex = -1;
    for (size_t i = 0; i < chatItems.size(); ++i) {
        const UiChatListItem &item = chatItems[i];
        if ((item.profileId == currentChat.first) && (item.chatId == currentChat.second)) {
            activeIndex = (int)i;
        }
        if (navigationFocused && (item.profileId == candidate.profileId) && (item.chatId == candidate.chatId)) {
            candidateIndex = (int)i;
        }
        bool isUnread = m_Model->GetChatIsUnreadLocked(item.profileId, item.chatId);
        unreads.push_back(isUnread);
    }

    werase(m_Win);
    wbkgd(m_Win, attribute | colorPair | ' ');

    if (navigationFocused) {
        const int contextWidth = std::max(m_W - 1, 0);
        const std::wstring prefix = filtering ? L" SEARCH: " : L"";
        std::wstring context;
        if (filtering && (contextWidth < (StrUtil::WStringWidth(prefix) + 1))) {
            context = (contextWidth == 1) ? L"_" : L"/_";
        } else {
            std::wstring query = m_Model->GetChatNavigationQueryLocked();
            const int queryWidth = std::max(contextWidth - StrUtil::WStringWidth(prefix) - (filtering ? 1 : 0), 0);
            while (!query.empty() && (StrUtil::WStringWidth(query) > queryWidth)) {
                query.erase(0, StrUtil::GetClusterEnd(query, 0));
            }
            context = prefix + query + (filtering ? L"_" : L"");
        }
        context = StrUtil::TrimPadWString(context, contextWidth);
        UiDrawUtil::AddWStr(m_Win, 0, 0, context);
    }
    werase(m_PaddedWin);
    wbkgd(m_PaddedWin, attribute | colorPair | ' ');
    wattron(m_PaddedWin, attribute | colorPair);

    if (!chatItems.empty()) {
        int height = m_PaddedH;
        int count = chatItems.size();
        int scrollIndex = navigationFocused ? candidateIndex : activeIndex;
        int offset = std::min(std::max(0, scrollIndex - ((height - 1) / 2)), std::max(0, count - height));
        int last = std::min((height + offset), count);
        if ((candidateIndex >= offset) && (candidateIndex < last)) {
            const int focusColor = UiColorConfig::GetListBorderColorPair(true /*p_Focused*/);
            const int row = candidateIndex - offset + 1;
            m_CandidateScreenRow = m_Y + row;
            mvwaddch(m_Win, row, 0, '>' | focusColor);
        }

        static const std::wstring mutedIndicator = StrUtil::ToWString(UiConfig::GetStr("muted_indicator"));
        static const std::wstring pinnedIndicator = StrUtil::ToWString(UiConfig::GetStr("pinned_indicator"));

        for (int i = offset; i < last; ++i) {
            const bool active = (i == activeIndex);
            if (active) {
                wattroff(m_PaddedWin, attribute);
                wattron(m_PaddedWin, attributeSelected);
                if (hasColorSelected) {
                    wattroff(m_PaddedWin, colorPair);
                    wattron(m_PaddedWin, colorPairSelected);
                }
            }

            int y = i - offset;
            static const std::wstring unreadIndicator = StrUtil::ToWString(" " + UiConfig::GetStr("unread_indicator"));
            const int unreadWidth = StrUtil::WStringWidth(unreadIndicator);
            const auto &item = chatItems[i];
            const bool reserveUnreadWidth = item.showMuteMarker && !mutedIndicator.empty() && unreads[i];
            const int nameWidth = reserveUnreadWidth ? std::max(m_PaddedW - unreadWidth, 0) : m_PaddedW;
            const bool pinned = m_Model->GetChatIsPinnedLocked(item.profileId, item.chatId);
            const auto name = item.DisplayName(nameWidth, emojiEnabled, pinned ? pinnedIndicator : L"", mutedIndicator);

            // selected color takes precedence over unread color for the highlighted
            // row
            const bool useUnreadColor = unreads[i] && !(active && hasColorSelected);
            if (useUnreadColor) {
                wattroff(m_PaddedWin, colorPair);
                wattron(m_PaddedWin, colorPairUnread);
            }

            UiDrawUtil::AddWStr(m_PaddedWin, y, 0, name);

            if (unreads[i]) {
                UiDrawUtil::AddWStr(m_PaddedWin, y, m_PaddedW - unreadWidth, unreadIndicator);
            }

            if (useUnreadColor) {
                wattroff(m_PaddedWin, colorPairUnread);
                wattron(m_PaddedWin, colorPair);
            }

            if (active) {
                wattroff(m_PaddedWin, attributeSelected);
                wattron(m_PaddedWin, attribute);
                if (hasColorSelected) {
                    wattroff(m_PaddedWin, colorPairSelected);
                    wattron(m_PaddedWin, colorPair);
                }
            }
        }
    } else if (navigationFocused) {
        const std::wstring emptyText = m_Model->GetChatNavigationQueryLocked().empty() ? L"No chats" : L"No matches";
        mvwaddnwstr(m_PaddedWin, 0, 0, emptyText.c_str(), std::min((int)emptyText.size(), m_PaddedW));
    }

    wattroff(m_PaddedWin, attribute | colorPair);
    wnoutrefresh(m_Win);
    wnoutrefresh(m_PaddedWin);
}

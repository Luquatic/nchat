// uihelpview.cpp
//
// Copyright (c) 2019-2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uihelpview.h"

#include <algorithm>

#include "strutil.h"
#include "uicolorconfig.h"
#include "uiconfig.h"
#include "uidrawutil.h"
#include "uikeyconfig.h"
#include "uimodel.h"

UiHelpView::UiHelpView(const UiViewParams &p_Params) : UiViewBase(p_Params) {}

void UiHelpView::Draw() {
  if (!m_Enabled || !m_Dirty)
    return;
  m_Dirty = false;

  curs_set(0);

  std::wstring vimBadge;
  if (m_Model->GetVimModeLocked()) {
    if (m_Model->GetChatNavigationFocusedLocked()) {
      vimBadge =
          m_Model->GetChatNavigationFilteringLocked() ? L" FILTER " : L" LIST ";
    } else if (m_Model->GetVimVisualLocked()) {
      vimBadge = L" VISUAL ";
    } else {
      vimBadge = m_Model->GetVimInsertModeLocked() ? L" INSERT " : L" NORMAL ";
    }
  }

  static std::wstring otherHelpItem = []() {
    std::vector<std::wstring> helpItems;
    AppendHelpItem("other_commands_help", "More", helpItems);
    return !helpItems.empty() ? L" | " + helpItems.at(0) : std::wstring();
  }();

  static std::vector<std::wstring> listDialogHelpItems = []() {
    std::vector<std::wstring> helpItems;
    AppendHelpItem("ok", "Select", helpItems);
    AppendHelpItem("cancel", "Cancel", helpItems);
    AppendHelpItem("abc", "AddFiltr", helpItems);
    AppendHelpItem("backspace", "DelFiltr", helpItems);
    return helpItems;
  }();

  static std::vector<std::wstring> fileListDialogHelpItems = []() {
    std::vector<std::wstring> helpItems;
    AppendHelpItem("ok", "Select", helpItems);
    AppendHelpItem("cancel", "Cancel", helpItems);
    AppendHelpItem("abc", "AddFiltr", helpItems);
    AppendHelpItem("backspace", "DelFiltr", helpItems);
    AppendHelpItem("left", "Parent", helpItems);
    return helpItems;
  }();

  static std::vector<std::wstring> messageDialogHelpItems = []() {
    std::vector<std::wstring> helpItems;
    AppendHelpItem("ok", "OK", helpItems);
    AppendHelpItem("cancel", "Cancel", helpItems);
    return helpItems;
  }();

  static std::vector<std::wstring> editMessageHelpItems = []() {
    std::vector<std::wstring> helpItems;
    AppendHelpItem("send_msg", "Save", helpItems);
    AppendHelpItem("cancel", "Cancel", helpItems);
    return helpItems;
  }();

  static const std::vector<std::wstring> vimEditMessageHelpItems = []() {
    std::vector<std::wstring> helpItems = editMessageHelpItems;
    AppendHelpItem("focus_chat_list", "ChatList", helpItems);
    return helpItems;
  }();

  static std::vector<std::wstring> mainPreHelpItems = []() {
    std::vector<std::wstring> helpItems;
    AppendHelpItem("send_msg", "SendMsg", helpItems);
    AppendHelpItem("next_chat", "NextChat", helpItems);
    AppendHelpItem("unread_chat", "JumpUnrd", helpItems);

    AppendHelpItem("quit", "Quit", helpItems);
    AppendHelpItem("select_emoji", "AddEmoji", helpItems);
    AppendHelpItem("goto_chat", "GotoChat", helpItems);
    AppendHelpItem("transfer", "SendFile", helpItems);

    return helpItems;
  }();

  static std::vector<std::wstring> mainPostHelpItems = []() {
    std::vector<std::wstring> helpItems;
    AppendHelpItem("ext_edit", "ExtEdit", helpItems);
    AppendHelpItem("ext_call", "ExtCall", helpItems);
    AppendHelpItem("find", "Find", helpItems);
    AppendHelpItem("find_next", "FindNext", helpItems);
    AppendHelpItem("select_contact", "AddrBook", helpItems);
    AppendHelpItem("select_mention", "Mention", helpItems);
    AppendHelpItem("select_skin_tone", "SkinTone", helpItems);
    AppendHelpItem("spell", "ExtSpell", helpItems);
    AppendHelpItem("auto_compose", "AutoComp", helpItems);
    AppendHelpItem("describe_image", "DescImg", helpItems);
    AppendHelpItem("decrease_list_width", "DecListW", helpItems);
    AppendHelpItem("increase_list_width", "IncListW", helpItems);

    AppendHelpItem("cut", "Cut", helpItems);
    AppendHelpItem("copy", "Copy", helpItems);
    AppendHelpItem("paste", "Paste", helpItems);

    AppendHelpItem("toggle_emoji", "TgEmoji", helpItems);
    AppendHelpItem("toggle_list", "TgList", helpItems);
    AppendHelpItem("toggle_top", "TgTop", helpItems);
    AppendHelpItem("toggle_help", "TgHelp", helpItems);

    return helpItems;
  }();

  static const std::vector<std::wstring> vimComposerHelpItems = []() {
    std::vector<std::wstring> helpItems;
    AppendHelpItem("focus_chat_list", "ChatList", helpItems);
    AppendHelpItem("send_msg", "Send", helpItems);
    return helpItems;
  }();

  static std::vector<std::wstring> vimNormalPreHelpItems = []() {
    std::vector<std::wstring> helpItems = vimComposerHelpItems;
    // helpItems.push_back(L"u Undo");
    // helpItems.push_back(L"vig SelectAll");
    // helpItems.push_back(L"j/k Chats");
    // helpItems.push_back(L"gg/G First/Last");
    // helpItems.push_back(L"J/K Messages");
    // helpItems.push_back(L"h/l Cursor");
    // helpItems.push_back(L"w/b Words");
    // helpItems.push_back(L"0/$ Line");
    // helpItems.push_back(L"i/a Insert");
    // helpItems.push_back(L"v Visual");
    AppendHelpItem("react", "React", helpItems);
    AppendHelpItem("transfer", "SendMedia", helpItems);
    return helpItems;
  }();

  static std::vector<std::wstring> vimInsertPreHelpItems = []() {
    std::vector<std::wstring> helpItems = vimComposerHelpItems;
    helpItems.push_back(L"Up/Down Messages");
    AppendHelpItem("react", "React", helpItems);
    AppendHelpItem("transfer", "SendMedia", helpItems);
    return helpItems;
  }();

  static std::vector<std::wstring> vimVisualPreHelpItems = []() {
    std::vector<std::wstring> helpItems = vimComposerHelpItems;
    // helpItems.push_back(L"Esc Normal");
    // helpItems.push_back(L"vig SelectAll");
    helpItems.push_back(L"h/j/k/l/w/b Select");
    helpItems.push_back(L"d/c/y/x Apply");
    AppendHelpItem("react", "React", helpItems);
    AppendHelpItem("transfer", "SendMedia", helpItems);
    return helpItems;
  }();

  static const auto chatListOpenHelpItems = [](bool p_Editing) {
    std::vector<std::wstring> helpItems;
    AppendHelpItem("focus_composer", p_Editing ? "BackToEdit" : "Open/Back",
                   helpItems);
    helpItems.push_back(L"Ctrl-M Mute");
    if (!UiKeyConfig::IsChatMuteKey(UiKeyConfig::GetKey("ok"))) {
      AppendHelpItem("ok", p_Editing ? "BackToEdit" : "Open", helpItems);
    }
    return helpItems;
  };

  static const auto chatNavigationHelpItems = [](bool p_Editing) {
    std::vector<std::wstring> helpItems = {L"j/k Navigate", L"/ Filter"};
    const std::vector<std::wstring> openHelpItems =
        chatListOpenHelpItems(p_Editing);
    helpItems.insert(helpItems.end(), openHelpItems.begin(),
                     openHelpItems.end());
    helpItems.push_back(L"Esc/q Back");
    AppendHelpItem("toggle_list", "TgList", helpItems);
    return helpItems;
  };

  static const auto chatFilterHelpItems = [](bool p_Editing) {
    std::vector<std::wstring> helpItems = chatListOpenHelpItems(p_Editing);
    std::vector<std::string> navigationKeys = {GetKeyDisplay("up"),
                                               GetKeyDisplay("down")};
    navigationKeys.erase(
        std::remove(navigationKeys.begin(), navigationKeys.end(), ""),
        navigationKeys.end());
    const std::string configuredKeys = StrUtil::Join(navigationKeys, "/");
    const std::string fixedHelp = "Ctrl-n/p Navigate";
    helpItems.push_back(StrUtil::ToWString(
        configuredKeys.empty() ? fixedHelp
                               : configuredKeys + " or " + fixedHelp));
    helpItems.push_back(L"Esc List");
    helpItems.push_back(L"Ctrl-x Clear");
    AppendHelpItem("toggle_list", "TgList", helpItems);
    return helpItems;
  };

  static std::vector<std::wstring> legacySelectHelpItems = []() {
    std::vector<std::wstring> helpItems;
    helpItems.insert(std::end(helpItems), std::begin(mainPreHelpItems),
                     std::end(mainPreHelpItems));

    AppendHelpItem("up", "PrevMsg", helpItems);
    AppendHelpItem("down", "NextMsg", helpItems);

    AppendHelpItem("delete_msg", "DelMsg", helpItems);
    AppendHelpItem("edit_msg", "EditMsg", helpItems);
    AppendHelpItem("open", "OpenFile", helpItems);
    AppendHelpItem("save", "SaveFile", helpItems);
    AppendHelpItem("open_link", "OpenLink", helpItems);

    AppendHelpItem("jump_quoted", "JumpQuoted", helpItems);
    AppendHelpItem("react", "AddReact", helpItems);
    AppendHelpItem("open_msg", "ExtView", helpItems);
    AppendHelpItem("forward_msg", "FwdMsg", helpItems);

    helpItems.insert(std::end(helpItems), std::begin(mainPostHelpItems),
                     std::end(mainPostHelpItems));
    return helpItems;
  }();

  static std::vector<std::wstring> legacyDefaultHelpItems = []() {
    std::vector<std::wstring> helpItems;
    helpItems.insert(std::end(helpItems), std::begin(mainPreHelpItems),
                     std::end(mainPreHelpItems));

    AppendHelpItem("up", "SelectMsg", helpItems);
    AppendHelpItem("delete_chat", "DelChat", helpItems);
    AppendHelpItem("archive_chat", "ArcChat", helpItems);
    AppendHelpItem("pin", "Pin", helpItems);

    helpItems.insert(std::end(helpItems), std::begin(mainPostHelpItems),
                     std::end(mainPostHelpItems));
    return helpItems;
  }();

  static std::vector<std::wstring> vimNormalSelectHelpItems = []() {
    std::vector<std::wstring> helpItems = vimNormalPreHelpItems;
    AppendHelpItem("open", "OpenMedia", helpItems);
    AppendHelpItem("save", "SaveMedia", helpItems);
    AppendHelpItem("describe_image", "Describe", helpItems);
    AppendHelpItem("delete_msg", "DelMsg", helpItems);
    AppendHelpItem("edit_msg", "EditMsg", helpItems);
    AppendHelpItem("open_link", "OpenLink", helpItems);
    AppendHelpItem("jump_quoted", "JumpQuoted", helpItems);
    AppendHelpItem("open_msg", "ExtView", helpItems);
    AppendHelpItem("forward_msg", "FwdMsg", helpItems);
    helpItems.insert(std::end(helpItems), std::begin(mainPostHelpItems),
                     std::end(mainPostHelpItems));
    return helpItems;
  }();

  static std::vector<std::wstring> vimInsertSelectHelpItems = []() {
    std::vector<std::wstring> helpItems = vimInsertPreHelpItems;
    AppendHelpItem("open", "OpenMedia", helpItems);
    AppendHelpItem("save", "SaveMedia", helpItems);
    AppendHelpItem("describe_image", "Describe", helpItems);
    AppendHelpItem("delete_msg", "DelMsg", helpItems);
    AppendHelpItem("edit_msg", "EditMsg", helpItems);
    AppendHelpItem("open_link", "OpenLink", helpItems);
    AppendHelpItem("jump_quoted", "JumpQuoted", helpItems);
    AppendHelpItem("open_msg", "ExtView", helpItems);
    AppendHelpItem("forward_msg", "FwdMsg", helpItems);
    helpItems.insert(std::end(helpItems), std::begin(mainPostHelpItems),
                     std::end(mainPostHelpItems));
    return helpItems;
  }();

  static std::vector<std::wstring> vimNormalDefaultHelpItems = []() {
    std::vector<std::wstring> helpItems = vimNormalPreHelpItems;
    AppendHelpItem("delete_chat", "DelChat", helpItems);
    AppendHelpItem("archive_chat", "ArcChat", helpItems);
    AppendHelpItem("pin", "Pin", helpItems);
    helpItems.insert(std::end(helpItems), std::begin(mainPostHelpItems),
                     std::end(mainPostHelpItems));
    return helpItems;
  }();

  static std::vector<std::wstring> vimInsertDefaultHelpItems = []() {
    std::vector<std::wstring> helpItems = vimInsertPreHelpItems;
    AppendHelpItem("delete_chat", "DelChat", helpItems);
    AppendHelpItem("archive_chat", "ArcChat", helpItems);
    AppendHelpItem("pin", "Pin", helpItems);
    helpItems.insert(std::end(helpItems), std::begin(mainPostHelpItems),
                     std::end(mainPostHelpItems));
    return helpItems;
  }();

  static std::vector<std::wstring> vimVisualSelectHelpItems = []() {
    std::vector<std::wstring> helpItems = vimVisualPreHelpItems;
    AppendHelpItem("open", "OpenMedia", helpItems);
    AppendHelpItem("save", "SaveMedia", helpItems);
    AppendHelpItem("describe_image", "Describe", helpItems);
    helpItems.insert(std::end(helpItems), std::begin(mainPostHelpItems),
                     std::end(mainPostHelpItems));
    return helpItems;
  }();

  static std::vector<std::wstring> vimVisualDefaultHelpItems = []() {
    std::vector<std::wstring> helpItems = vimVisualPreHelpItems;
    helpItems.insert(std::end(helpItems), std::begin(mainPostHelpItems),
                     std::end(mainPostHelpItems));
    return helpItems;
  }();

  static std::vector<std::wstring> listDialogHelpViews;
  static std::vector<std::wstring> fileListDialogHelpViews;
  static std::vector<std::wstring> messageDialogHelpViews;
  static std::vector<std::wstring> editMessageHelpViews;
  static std::vector<std::wstring> vimEditMessageHelpViews;
  static std::vector<std::wstring> legacySelectHelpViews;
  static std::vector<std::wstring> legacyDefaultHelpViews;
  static std::vector<std::wstring> vimNormalSelectHelpViews;
  static std::vector<std::wstring> vimInsertSelectHelpViews;
  static std::vector<std::wstring> vimNormalDefaultHelpViews;
  static std::vector<std::wstring> vimInsertDefaultHelpViews;
  static std::vector<std::wstring> vimVisualSelectHelpViews;
  static std::vector<std::wstring> vimVisualDefaultHelpViews;
  static std::vector<std::wstring> chatNavigationHelpViews;
  static std::vector<std::wstring> chatFilterHelpViews;
  static std::vector<std::wstring> editChatNavigationHelpViews;
  static std::vector<std::wstring> editChatFilterHelpViews;

  static int prevMaxW = 0;
  const int maxW = m_W - 2 - (int)vimBadge.size();
  if (maxW != prevMaxW) {
    prevMaxW = maxW;

    listDialogHelpViews =
        GetHelpViews(maxW, listDialogHelpItems, otherHelpItem);
    fileListDialogHelpViews =
        GetHelpViews(maxW, fileListDialogHelpItems, otherHelpItem);
    messageDialogHelpViews =
        GetHelpViews(maxW, messageDialogHelpItems, otherHelpItem);
    editMessageHelpViews =
        GetHelpViews(maxW, editMessageHelpItems, otherHelpItem);
    vimEditMessageHelpViews =
        GetHelpViews(maxW, vimEditMessageHelpItems, otherHelpItem);
    legacySelectHelpViews =
        GetHelpViews(maxW, legacySelectHelpItems, otherHelpItem);
    legacyDefaultHelpViews =
        GetHelpViews(maxW, legacyDefaultHelpItems, otherHelpItem);
    vimNormalSelectHelpViews =
        GetHelpViews(maxW, vimNormalSelectHelpItems, otherHelpItem);
    vimInsertSelectHelpViews =
        GetHelpViews(maxW, vimInsertSelectHelpItems, otherHelpItem);
    vimNormalDefaultHelpViews =
        GetHelpViews(maxW, vimNormalDefaultHelpItems, otherHelpItem);
    vimInsertDefaultHelpViews =
        GetHelpViews(maxW, vimInsertDefaultHelpItems, otherHelpItem);
    vimVisualSelectHelpViews =
        GetHelpViews(maxW, vimVisualSelectHelpItems, otherHelpItem);
    vimVisualDefaultHelpViews =
        GetHelpViews(maxW, vimVisualDefaultHelpItems, otherHelpItem);
    chatNavigationHelpViews =
        GetHelpViews(maxW, chatNavigationHelpItems(false), otherHelpItem);
    chatFilterHelpViews =
        GetHelpViews(maxW, chatFilterHelpItems(false), otherHelpItem);
    editChatNavigationHelpViews =
        GetHelpViews(maxW, chatNavigationHelpItems(true), otherHelpItem);
    editChatFilterHelpViews =
        GetHelpViews(maxW, chatFilterHelpItems(true), otherHelpItem);
  }

  static int colorPair = UiColorConfig::GetColorPair("help_color");
  static int attribute = UiColorConfig::GetAttribute("help_attr");

  werase(m_Win);
  wbkgd(m_Win, attribute | colorPair | ' ');
  wattron(m_Win, attribute | colorPair);

  std::wstring wstr;
  if (m_Model->GetFileListDialogActiveLocked()) {
    wstr = fileListDialogHelpViews.at(m_Model->GetHelpOffsetLocked() %
                                      fileListDialogHelpViews.size());
  } else if (m_Model->GetListDialogActiveLocked()) {
    wstr = listDialogHelpViews.at(m_Model->GetHelpOffsetLocked() %
                                  listDialogHelpViews.size());
  } else if (m_Model->GetMessageDialogActiveLocked()) {
    wstr = messageDialogHelpViews.at(m_Model->GetHelpOffsetLocked() %
                                     messageDialogHelpViews.size());
  } else if (m_Model->GetChatNavigationFocusedLocked()) {
    const bool filtering = m_Model->GetChatNavigationFilteringLocked();
    const bool editing = m_Model->GetEditMessageActiveLocked();
    const std::vector<std::wstring> &helpViews =
        editing ? (filtering ? editChatFilterHelpViews
                             : editChatNavigationHelpViews)
                : (filtering ? chatFilterHelpViews : chatNavigationHelpViews);
    wstr = helpViews.at(m_Model->GetHelpOffsetLocked() % helpViews.size());
  } else if (m_Model->GetEditMessageActiveLocked()) {
    const std::vector<std::wstring> &helpViews = m_Model->GetVimModeLocked()
                                                     ? vimEditMessageHelpViews
                                                     : editMessageHelpViews;
    wstr = helpViews.at(m_Model->GetHelpOffsetLocked() % helpViews.size());
  } else if (m_Model->GetSelectMessageActiveLocked()) {
    const std::vector<std::wstring> &helpViews =
        !m_Model->GetVimModeLocked() ? legacySelectHelpViews
                                     : (m_Model->GetVimVisualLocked()
                                            ? vimVisualSelectHelpViews
                                            : (m_Model->GetVimInsertModeLocked()
                                                   ? vimInsertSelectHelpViews
                                                   : vimNormalSelectHelpViews));
    wstr = helpViews.at(m_Model->GetHelpOffsetLocked() % helpViews.size());
  } else {
    const std::vector<std::wstring> &helpViews =
        !m_Model->GetVimModeLocked()
            ? legacyDefaultHelpViews
            : (m_Model->GetVimVisualLocked()
                   ? vimVisualDefaultHelpViews
                   : (m_Model->GetVimInsertModeLocked()
                          ? vimInsertDefaultHelpViews
                          : vimNormalDefaultHelpViews));
    wstr = helpViews.at(m_Model->GetHelpOffsetLocked() % helpViews.size());
  }

  wstr = StrUtil::TrimPadWString(vimBadge + L" " + wstr, m_W);
  UiDrawUtil::AddWStr(m_Win, 0, 0, wstr, m_W);

  wattroff(m_Win, attribute | colorPair);

  if (!vimBadge.empty()) {
    std::string badgeKey = "vim_normal";
    if (m_Model->GetChatNavigationFocusedLocked())
      badgeKey = "vim_normal";
    else if (m_Model->GetVimVisualLocked())
      badgeKey = "vim_visual";
    else if (m_Model->GetVimInsertModeLocked())
      badgeKey = "vim_insert";
    int badgePair = UiColorConfig::GetColorPair(badgeKey + "_color");
    int badgeAttr = UiColorConfig::GetAttribute(badgeKey + "_attr");
    wattron(m_Win, badgeAttr | badgePair);
    UiDrawUtil::AddWStr(m_Win, 0, 0, vimBadge, m_W);
    wattroff(m_Win, badgeAttr | badgePair);
  }

  wnoutrefresh(m_Win);
}

std::vector<std::wstring>
UiHelpView::GetHelpViews(const int p_MaxW,
                         const std::vector<std::wstring> &p_HelpItems,
                         const std::wstring &p_OtherHelpItem) {
  std::vector<std::wstring> helpViews;
  std::wstring helpView = StrUtil::Join(p_HelpItems, L" | ");
  if (StrUtil::WStringWidth(helpView) <= p_MaxW) {
    helpViews.push_back(helpView);
  } else {
    helpView.clear();
    for (int i = 0; i < (int)p_HelpItems.size(); ++i) {
      if (helpView.empty()) {
        helpView = p_HelpItems.at(i);
      } else {
        if (StrUtil::WStringWidth(helpView + L" | " + p_HelpItems.at(i) +
                                  p_OtherHelpItem) < p_MaxW) {
          helpView += L" | " + p_HelpItems.at(i);
        } else {
          helpView += p_OtherHelpItem;
          helpViews.push_back(helpView);
          helpView = p_HelpItems.at(i);
        }
      }
    }

    if (!helpView.empty()) {
      helpView += p_OtherHelpItem;
      helpViews.push_back(helpView);
    }
  }

  return helpViews;
}

void UiHelpView::AppendHelpItem(const std::string &p_Func,
                                const std::string &p_Desc,
                                std::vector<std::wstring> &p_HelpItems) {
  const std::string keyDisplay = GetKeyDisplay(p_Func);
  if (!keyDisplay.empty()) {
    const std::string helpItem = keyDisplay + " " + p_Desc;
    p_HelpItems.push_back(StrUtil::ToWString(helpItem));
  }
}

std::string UiHelpView::GetKeyDisplay(const std::string &p_Func) {
  if (p_Func == "abc")
    return "abc";

  const std::vector<std::string> keyNames =
      UiKeyConfig::SplitKeyList(UiKeyConfig::GetStr(p_Func));
  const std::string &keyName = keyNames.front();
  if ((keyNames.size() == 1) && UiKeyConfig::IsPlainKey(keyName)) {
    return keyName;
  } else if ((keyName.size() == 9) && (keyName.substr(0, 8) == "KEY_CTRL")) {
    static const std::string helpPrefixCtrl =
        UiConfig::GetStr("help_prefix_ctrl");
    return helpPrefixCtrl + keyName.substr(8, 1);
  } else if (std::count(keyName.begin(), keyName.end(), '\\') == 2) {
    const std::string keyStr = StrUtil::StrFromOct(keyName);
    if ((keyStr.size() == 2) && (keyStr.at(0) == '\33') &&
        StrUtil::IsValidTextKey(keyStr.at(1))) {
      static const std::string helpPrefixMeta =
          UiConfig::GetStr("help_prefix_meta");
      return helpPrefixMeta + keyStr.substr(1);
    }
  } else if (keyName == "KEY_RETURN") {
    return "\xe2\x8f\x8e";
  } else if (keyName == "KEY_TAB") {
    return "Tab";
  } else if (keyName == "KEY_BTAB") {
    return "STab";
  } else if (keyName == "KEY_UP") {
    return "\xe2\x86\x91";
  } else if (keyName == "KEY_DOWN") {
    return "\xe2\x86\x93";
  } else if (keyName == "KEY_LEFT") {
    return "\xe2\x86\x90";
  } else if (keyName == "KEY_RIGHT") {
    return "\xe2\x86\x92";
  } else if (keyName == "KEY_BACKSPACE") {
    return "\xe2\x8c\xab";
  } else if ((keyName.compare(0, 5, "KEY_F") == 0) &&
             StrUtil::IsInteger(keyName.substr(5)) &&
             (UiKeyConfig::GetKeyCode(keyName) != -1)) {
    return keyName.substr(4);
  }

  if (((p_Func == "focus_chat_list") || (p_Func == "focus_composer")) &&
      (UiKeyConfig::GetKey(p_Func) != -1)) {
    return keyName;
  }

  return "";
}

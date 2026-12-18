// uinotificationpolicy.h - Desktop and bell decisions for incoming activity
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "protocol.h"

namespace UiNotificationPolicy {
struct Context {
  Context(std::function<std::string(const std::string &)> p_ContactName,
          std::function<std::string()> p_ProfileSuffix)
      : contactName(std::move(p_ContactName)),
        profileSuffix(std::move(p_ProfileSuffix)) {}

  const ChatInfo *chat =
      nullptr; // Includes the unread state before this event.
  const int64_t *connectTime = nullptr;
  int64_t now = 0;
  bool terminalActive = false;
  bool currentChat = false;
  bool desktopEnabled = false;
  bool desktopInactive = false;
  bool desktopActiveCurrent = false;
  bool desktopActiveNoncurrent = false;
  bool bellInactive = false;
  bool bellActive = false;
  bool hasSyncedChatMute = false;
  bool chatForceMuted = false;
  bool mutedNotifyUnread = false;
  bool notifyEveryUnread = false;
  const std::function<std::string(const std::string &)> contactName;
  const std::function<std::string()> profileSuffix;
};

struct Effects {
  bool desktop = false;
  bool bell = false;
  std::string title;
  std::string body;
};

// Insertions refer to the original batch entries, in arrival order.
Effects Evaluate(const Context &p_Context, const NewMessagesNotify &p_Batch,
                 const std::vector<const ChatMessage *> &p_Inserted);
Effects Evaluate(const Context &p_Context,
                 const NewMessageReactionsNotify &p_Reaction,
                 const ChatMessage *p_InMemoryTarget);
} // namespace UiNotificationPolicy

// uinotificationpolicy.cpp
#include "uinotificationpolicy.h"

#include <cstdint>
#include <string>
#include <vector>

#include "protocol.h"
#include "uireactionpreview.h"

namespace {
using UiNotificationPolicy::Context;
using UiNotificationPolicy::Effects;

bool IsChatMuted(const Context &p_Context, int64_t p_NotificationTime,
                 int64_t p_MuteUntil) {
  const auto now = p_NotificationTime != 0 ? p_NotificationTime : p_Context.now;
  return p_Context.chatForceMuted ||
         (p_MuteUntil == MuteUntilUnknown
              ? p_Context.chat->IsMuteActive(now)
              : IsMuteUntilActive(p_MuteUntil, now));
}

bool IsChatEligibleForNotification(const Context &p_Context,
                                   int64_t p_NotificationTime,
                                   int64_t p_MuteUntil) {
  return p_Context.chat && !p_Context.chat->isArchived &&
         (!IsChatMuted(p_Context, p_NotificationTime, p_MuteUntil) ||
          p_Context.mutedNotifyUnread);
}

bool IsAfterConnect(const Context &p_Context, int64_t p_Time) {
  return p_Context.connectTime && (p_Time > *p_Context.connectTime);
}

bool ShouldNotifyDesktop(const Context &p_Context, int64_t p_NotificationTime,
                         int64_t p_MuteUntil) {
  if (!p_Context.desktopEnabled ||
      (p_Context.hasSyncedChatMute &&
       IsChatMuted(p_Context, p_NotificationTime, p_MuteUntil)))
    return false;
  if (!p_Context.terminalActive)
    return p_Context.desktopInactive;
  return p_Context.currentChat ? p_Context.desktopActiveCurrent
                               : p_Context.desktopActiveNoncurrent;
}

void SetDesktop(Effects &p_Effects, const Context &p_Context,
                const std::string &p_ChatId, const std::string &p_SenderId,
                const std::string &p_Body) {
  std::string name = p_Context.contactName(p_SenderId);
  if (p_SenderId != p_ChatId)
    name = p_Context.contactName(p_ChatId) + " - " + name;
  p_Effects.desktop = true;
  p_Effects.title = name + p_Context.profileSuffix();
  p_Effects.body = p_Body;
}
} // namespace

UiNotificationPolicy::Effects UiNotificationPolicy::Evaluate(
    const Context &p_Context, const NewMessagesNotify &p_Batch,
    const std::vector<const ChatMessage *> &p_Inserted) {
  if (!p_Batch.success || p_Batch.cached || p_Batch.suppressNotification ||
      !IsChatEligibleForNotification(p_Context, p_Batch.notificationTime,
                                     p_Batch.notificationMuteUntil))
    return {};
  if (p_Context.chat->isUnread && !p_Context.notifyEveryUnread)
    return {};

  const ChatMessage *candidate = nullptr;
  for (const ChatMessage *message : p_Inserted) {
    if (message->isOutgoing || message->isRead ||
        !IsAfterConnect(p_Context, message->timeSent))
      continue;
    if (!candidate || (message->timeSent > candidate->timeSent))
      candidate = message;
  }
  if (!candidate)
    return {};

  Effects effects;
  effects.bell =
      p_Context.terminalActive ? p_Context.bellActive : p_Context.bellInactive;
  if (!p_Batch.suppressDesktopNotification &&
      ShouldNotifyDesktop(p_Context, p_Batch.notificationTime,
                          p_Batch.notificationMuteUntil)) {
    const auto &body = candidate->notificationBody.empty()
                           ? candidate->text
                           : candidate->notificationBody;
    SetDesktop(effects, p_Context, p_Batch.chatId, candidate->senderId, body);
  }
  return effects;
}

UiNotificationPolicy::Effects
UiNotificationPolicy::Evaluate(const Context &p_Context,
                               const NewMessageReactionsNotify &p_Reaction,
                               const ChatMessage *p_InMemoryTarget) {
  if (p_Reaction.suppressDesktopNotification ||
      (p_Reaction.liveReactionTime == 0) ||
      !IsAfterConnect(p_Context, p_Reaction.liveReactionTime) ||
      !IsChatEligibleForNotification(p_Context, p_Reaction.notificationTime,
                                     p_Reaction.notificationMuteUntil) ||
      !ShouldNotifyDesktop(p_Context, p_Reaction.notificationTime,
                           p_Reaction.notificationMuteUntil))
    return {};

  const auto &senders = p_Reaction.reactions.senderEmojis;
  if (senders.size() != 1)
    return {};
  const auto &reaction = *senders.begin();
  if (reaction.first == s_ReactionsSelfId)
    return {};

  const ChatMessage *target = p_InMemoryTarget;
  if (!target && !p_Reaction.cachedTarget.empty())
    target = &p_Reaction.cachedTarget.front();
  if (!target)
    return {};

  const auto body = UiReactionPreview(*target, reaction.second);
  if (body.empty())
    return {};

  Effects effects;
  SetDesktop(effects, p_Context, p_Reaction.chatId, reaction.first, body);
  return effects;
}

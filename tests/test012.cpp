// test012.cpp - Message and reaction notification policy
#include "uinotificationpolicy.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <future>
#include <string>
#include <vector>

#include "appconfig.h"
#include "fileutil.h"
#include "messagecache.h"
#include "protocol.h"
#include "uichatnavigation.h"
#include "unittest.h"

namespace {
using UiNotificationPolicy::Context;
using UiNotificationPolicy::Effects;
using UiNotificationPolicy::Evaluate;
using unittest::ExpectEqualFun;
using unittest::ExpectTrueFun;

struct NotificationContext {
  ChatInfo chat;
  int64_t connected = 100;
  Context context;

  explicit NotificationContext(const std::string &p_ProfileSuffix = "")
      : context(
            [](const std::string &p_Id) {
              return (p_Id == "alice") ? "Alice" : "Weekend";
            },
            [p_ProfileSuffix] { return p_ProfileSuffix; }) {
    context.chat = &chat;
    context.connectTime = &connected;
    context.desktopEnabled = true;
    context.desktopInactive = true;
    context.bellInactive = true;
  }
};

ChatMessage Incoming(int64_t p_Time, const std::string &p_Text) {
  ChatMessage message;
  message.id = std::to_string(p_Time);
  message.senderId = "alice";
  message.timeSent = p_Time;
  message.isOutgoing = false;
  message.text = p_Text;
  return message;
}

NewMessagesNotify MessageBatch() {
  NewMessagesNotify batch("profile");
  batch.success = true;
  batch.chatId = "alice";
  batch.chatMessages = {Incoming(101, "Hello")};
  return batch;
}

void ExpectSilent(const Effects &p_Effects) {
  ExpectFalse(p_Effects.desktop);
  ExpectFalse(p_Effects.bell);
}

void TestMessageProvenance() {
  NotificationContext state;
  auto batch = MessageBatch();
  auto &message = batch.chatMessages.front();
  const auto notify = [&] {
    return Evaluate(state.context, batch, {&message});
  };

  const auto effects = notify();
  ExpectTrue(effects.desktop);
  ExpectTrue(effects.bell);
  ExpectEqual(std::string, effects.title, "Alice");
  ExpectEqual(std::string, effects.body, "Hello");

  batch.cached = true;
  ExpectSilent(notify());
  batch.cached = false;
  ExpectSilent(Evaluate(state.context, batch,
                        {})); // The batch only updated existing messages.
  message.timeSent = 99;
  ExpectSilent(notify());
  message.timeSent = 100;
  ExpectSilent(notify());
  message.timeSent = 101;
  state.context.connectTime = nullptr;
  ExpectSilent(notify());
}

void TestBatchPreview() {
  NotificationContext state(" @ Work");
  auto batch = MessageBatch();
  batch.chatId = "group";
  batch.chatMessages = {Incoming(102, "First insertion"),
                        Incoming(104, "Caption"),
                        Incoming(103, "Later arrival with an older timestamp"),
                        Incoming(105, "Already read"),
                        Incoming(108, "Outgoing is the latest stored message"),
                        Incoming(107, "Duplicate update")};
  auto &messages = batch.chatMessages;
  messages[1].notificationBody = "Sent a photo";
  messages[3].isRead = true;
  messages[4].isOutgoing = true;
  const std::vector<const ChatMessage *> inserted = {
      &messages[0], &messages[1], &messages[2], &messages[3], &messages[4]};

  const auto effects = Evaluate(state.context, batch, inserted);
  ExpectTrue(effects.desktop);
  ExpectTrue(effects.bell);
  ExpectEqual(std::string, effects.title, "Weekend - Alice @ Work");
  ExpectEqual(std::string, effects.body, "Sent a photo");

  messages[1].notificationBody.clear();
  ExpectEqual(std::string, Evaluate(state.context, batch, inserted).body,
              "Caption");
}

void TestMessageSettings() {
  NotificationContext state;
  const auto batch = MessageBatch();
  const auto notify = [&] {
    return Evaluate(state.context, batch, {&batch.chatMessages.front()});
  };

  state.chat.isUnread = true;
  ExpectSilent(notify());
  state.context.notifyEveryUnread = true;
  ExpectTrue(notify().desktop);
  ExpectTrue(notify().bell);
  state.chat.isMuted = true;
  ExpectSilent(notify());
  state.context.mutedNotifyUnread = true;
  ExpectTrue(notify().desktop);
  ExpectTrue(notify().bell);
  state.chat.isArchived = true;
  ExpectSilent(notify());
  state.chat.isArchived = false;
  state.context.chat = nullptr;
  ExpectSilent(notify());
}

void TestFocusAndDelivery() {
  NotificationContext state;
  const auto batch = MessageBatch();
  const auto notify = [&] {
    return Evaluate(state.context, batch, {&batch.chatMessages.front()});
  };

  state.context.bellInactive = false;
  ExpectTrue(notify().desktop);
  ExpectFalse(notify().bell);
  state.context.terminalActive = true;
  state.context.currentChat = true;
  state.context.bellActive = true;
  state.context.desktopActiveNoncurrent = true;
  ExpectFalse(notify().desktop);
  ExpectTrue(notify().bell);

  state.context.currentChat = false;
  ExpectTrue(notify().desktop);
  ExpectTrue(notify().bell);
  state.context.desktopActiveNoncurrent = false;
  state.context.desktopActiveCurrent = true;
  ExpectFalse(notify().desktop);
  state.context.currentChat = true;
  ExpectTrue(notify().desktop);
  state.context.bellActive = false;
  ExpectFalse(notify().bell);

  state.context.terminalActive = false;
  state.context.desktopEnabled = false;
  state.context.bellInactive = true;
  ExpectFalse(notify().desktop);
  ExpectTrue(notify().bell);
}

NewMessageReactionsNotify LiveReaction() {
  NewMessageReactionsNotify reaction("profile");
  reaction.chatId = "group";
  reaction.liveReactionTime = 101;
  reaction.reactions.senderEmojis["alice"] = "👍";
  reaction.reactions.needConsolidationWithCache = true;
  return reaction;
}

void TestReactionTargetAndDelivery() {
  NotificationContext state(" @ Work");
  state.chat.isUnread = true;
  auto reaction = LiveReaction();
  ChatMessage target;
  target.text = "Coffee";

  const auto inMemory = Evaluate(state.context, reaction, &target);
  ExpectTrue(inMemory.desktop);
  ExpectFalse(inMemory.bell);
  ExpectEqual(std::string, inMemory.title, "Weekend - Alice @ Work");
  ExpectEqual(std::string, inMemory.body, "Reacted 👍 to \"Coffee\"");
  ExpectSilent(Evaluate(state.context, reaction, nullptr));

  reaction.cachedTarget.push_back(target);
  const auto fromCache = Evaluate(state.context, reaction, nullptr);
  ExpectTrue(fromCache.desktop);
  ExpectFalse(fromCache.bell);
  ExpectEqual(std::string, fromCache.body, "Reacted 👍 to \"Coffee\"");
  target.text = "Tea";
  ExpectEqual(std::string, Evaluate(state.context, reaction, &target).body,
              "Reacted 👍 to \"Tea\"");
  target.isDeleted = true;
  ExpectSilent(Evaluate(state.context, reaction,
                        &target)); // The cache still has the undeleted copy.
  target.isDeleted = false;
  target.isOutgoing = false;
  ExpectSilent(Evaluate(state.context, reaction, &target));
}

void TestReactionProvenanceAndSettings() {
  NotificationContext state;
  auto reaction = LiveReaction();
  ChatMessage target;
  const auto notify = [&] {
    return Evaluate(state.context, reaction, &target);
  };

  reaction.liveReactionTime = 100;
  ExpectSilent(notify());
  reaction.liveReactionTime = 0;
  reaction.reactions.needConsolidationWithCache = false;
  ExpectSilent(notify()); // A consolidated update carries no live provenance.
  reaction.liveReactionTime = 101;
  reaction.reactions.senderEmojis["bob"] = "👍";
  ExpectSilent(notify());
  reaction.reactions.senderEmojis = {{s_ReactionsSelfId, "👍"}};
  ExpectSilent(notify());
  reaction.reactions.senderEmojis = {{"alice", ""}};
  ExpectSilent(notify());

  reaction.reactions.senderEmojis["alice"] = "👍";
  state.chat.isMuted = true;
  ExpectSilent(notify());
  state.context.mutedNotifyUnread = true;
  ExpectEqual(std::string, notify().body, "Reacted 👍 to your message");
  state.context.desktopInactive = false;
  ExpectSilent(notify());
  state.context.desktopInactive = true;
  state.chat.isArchived = true;
  ExpectSilent(notify());
  state.context.chat = nullptr;
  ExpectSilent(notify());
}

void TestWhatsAppMuteNotificationEffects() {
  NotificationContext state;
  state.context.hasSyncedChatMute = true;
  auto batch = MessageBatch();
  batch.chatId = "group";
  auto &message = batch.chatMessages.front();
  message.quotedId = "quoted-message";
  message.text = "@you, a reply";
  auto reaction = LiveReaction();
  ChatMessage target;
  target.text = "Coffee";

  const auto notifyMessage = [&] {
    return Evaluate(state.context, batch, {&message});
  };
  const auto notifyReaction = [&] {
    return Evaluate(state.context, reaction, &target);
  };

  ExpectTrue(notifyMessage().desktop);
  ExpectTrue(notifyMessage().bell);
  ExpectTrue(notifyReaction().desktop);

  state.chat.isMuted = true;
  ExpectSilent(notifyMessage());
  ExpectSilent(notifyReaction());
  state.context.mutedNotifyUnread = true;
  ExpectFalse(notifyMessage().desktop);
  ExpectTrue(notifyMessage().bell);
  ExpectSilent(notifyReaction());

  state.chat.isMuted = false;
  message.timeSent = 102;
  reaction.liveReactionTime = 102;
  ExpectTrue(notifyMessage().desktop);
  ExpectTrue(notifyMessage().bell);
  ExpectTrue(notifyReaction().desktop);
}

void TestWhatsAppTimedMuteNotificationEffects() {
  NotificationContext state;
  state.context.hasSyncedChatMute = true;
  state.chat.isMuted = true;
  state.chat.muteUntil = 5000;
  auto batch = MessageBatch();
  auto reaction = LiveReaction();
  ChatMessage target;
  target.text = "Coffee";

  const auto messageEffects = [&] {
    return Evaluate(state.context, batch, {&batch.chatMessages.front()});
  };
  const auto reactionEffects = [&] {
    return Evaluate(state.context, reaction, &target);
  };

  state.context.now = 4999;
  ExpectSilent(messageEffects());
  ExpectSilent(reactionEffects());
  state.context.mutedNotifyUnread = true;
  ExpectFalse(messageEffects().desktop);
  ExpectTrue(messageEffects().bell);
  ExpectSilent(reactionEffects());

  state.context.now = 5000;
  state.context.mutedNotifyUnread = false;
  batch.notificationTime = 4999;
  reaction.notificationTime = 4999;
  ExpectSilent(messageEffects());
  ExpectSilent(reactionEffects());

  batch.notificationTime = 5000;
  reaction.notificationTime = 5000;
  batch.suppressNotification = true;
  ExpectSilent(messageEffects());
  batch.suppressNotification = false;
  ExpectTrue(messageEffects().desktop);
  ExpectTrue(messageEffects().bell);
  ExpectTrue(reactionEffects().desktop);
}

void TestWhatsAppAlertSnapshotAndDesktopGate() {
  NotificationContext state;
  state.context.hasSyncedChatMute = true;
  auto batch = MessageBatch();
  auto reaction = LiveReaction();
  ChatMessage target;
  target.text = "Coffee";
  const auto messageEffects = [&] {
    return Evaluate(state.context, batch, {&batch.chatMessages.front()});
  };
  const auto reactionEffects = [&] {
    return Evaluate(state.context, reaction, &target);
  };

  // The mute has been stored, but the chat model is still unmuted.
  batch.notificationMuteUntil = MuteUntilForever;
  reaction.notificationMuteUntil = MuteUntilForever;
  ExpectSilent(messageEffects());
  ExpectSilent(reactionEffects());
  state.context.mutedNotifyUnread = true;
  ExpectTrue(messageEffects().bell);
  ExpectFalse(messageEffects().desktop);

  // Reconciliation or a failed store read gates desktop only. When the read
  // failed the bell still uses the last visible mute and existing preferences.
  batch.notificationMuteUntil = MuteUntilUnknown;
  reaction.notificationMuteUntil = MuteUntilUnknown;
  batch.suppressDesktopNotification = true;
  reaction.suppressDesktopNotification = true;
  state.chat.isMuted = true;
  ExpectTrue(messageEffects().bell);
  ExpectFalse(messageEffects().desktop);
  ExpectSilent(reactionEffects());
  state.context.mutedNotifyUnread = false;
  ExpectSilent(messageEffects());

  // A stored unmute also wins before the UI processes the callback.
  batch.notificationMuteUntil = 0;
  reaction.notificationMuteUntil = 0;
  batch.suppressDesktopNotification = false;
  reaction.suppressDesktopNotification = false;
  ExpectTrue(messageEffects().bell);
  ExpectTrue(messageEffects().desktop);
  ExpectTrue(reactionEffects().desktop);

  // A Channel or status can still use the ordinary mute/notify preference.
  batch.notificationMuteUntil = MuteUntilUnknown;
  reaction.notificationMuteUntil = MuteUntilUnknown;
  state.context.hasSyncedChatMute = false;
  state.context.mutedNotifyUnread = true;
  ExpectTrue(messageEffects().desktop);
  ExpectTrue(reactionEffects().desktop);
}

void TestWhatsAppCachedMuteOnRestart() {
  char cacheDir[] = "nchat-mute-test-XXXXXX";
  ExpectTrue(mkdtemp(cacheDir) != nullptr);
  FileUtil::SetApplicationDir(cacheDir);
  AppConfig::Init();

  const std::string profileId = "WhatsAppMd_test";
  const std::string phoneChat = "123@s.whatsapp.net";
  const std::string lidChat = "456@lid";
  const std::string quietGroup = "789@g.us";
  const std::string settingsOnly = "1000@lid";
  MessageCache::Init();
  MessageCache::AddProfile(profileId, false, 0, true, false);
  auto cachedMessage = Incoming(101, "Previously read");
  cachedMessage.isRead = true;
  MessageCache::AddMessages(profileId, phoneChat, "", {cachedMessage});
  MessageCache::AddMessages(profileId, lidChat, "", {cachedMessage});
  auto mute = std::make_shared<UpdateMuteNotify>(profileId);
  mute->success = true;
  mute->chatId = phoneChat;
  mute->alternateChatId = lidChat;
  mute->isMuted = true;
  mute->muteUntil = 5000;
  MessageCache::AddFromServiceMessage(profileId, mute);
  auto unseenMute = std::make_shared<UpdateMuteNotify>(profileId);
  unseenMute->success = true;
  unseenMute->chatId = settingsOnly;
  unseenMute->isMuted = true;
  unseenMute->muteUntil = MuteUntilForever;
  MessageCache::AddFromServiceMessage(profileId, unseenMute);
  // A subsequent history chat snapshot does not contain a mute deadline.
  ChatInfo historyChat;
  historyChat.id = phoneChat;
  ChatInfo quietChat;
  quietChat.id = quietGroup;
  quietChat.isMuted = true;
  quietChat.lastMessageTime = 87;
  MessageCache::AddChats(profileId, {historyChat, quietChat});
  MessageCache::Cleanup();

  MessageCache::Init();
  MessageCache::AddProfile(profileId, false, 0, false, false);
  const auto discovered = MessageCache::GetChatIdsSync(profileId);
  ExpectTrue(std::find(discovered.begin(), discovered.end(), quietGroup) !=
             discovered.end());
  ExpectTrue(std::find(discovered.begin(), discovered.end(), settingsOnly) ==
             discovered.end());
  std::promise<std::vector<ChatInfo>> fetched;
  auto chats = fetched.get_future();
  MessageCache::SetMessageHandler([&](std::shared_ptr<ServiceMessage> message) {
    if (message->GetMessageType() == NewChatsNotifyType) {
      fetched.set_value(
          std::static_pointer_cast<NewChatsNotify>(message)->chatInfos);
    }
  });
  MessageCache::FetchChats(profileId, {});
  const bool ready =
      chats.wait_for(std::chrono::seconds(2)) == std::future_status::ready;
  MessageCache::Cleanup();
  AppConfig::Cleanup();
  FileUtil::RmDir(cacheDir);
  ExpectTrue(ready);
  const auto rows = chats.get();
  ExpectEqual(size_t, rows.size(), 3);

  for (const auto &chat : rows) {
    if (chat.id == quietGroup) {
      ExpectTrue(chat.IsMuteActive(5001));
      ExpectEqual(int64_t, chat.lastMessageTime, 87);
      continue;
    }
    NotificationContext state;
    state.chat = chat;
    state.context.hasSyncedChatMute = true;
    auto batch = MessageBatch();
    batch.chatId = chat.id;
    const auto notify = [&] {
      return Evaluate(state.context, batch, {&batch.chatMessages.front()});
    };
    const auto label = [&](int64_t now) {
      return UiChatListItem{profileId, chat.id, "Alice", "Alice",
                            chat.IsMuteActive(now)}
          .DisplayName(7, false, L"", L"");
    };
    state.context.now = 4999;
    ExpectEqual(std::wstring, label(4999), L"Alice ");
    ExpectSilent(notify());
    state.context.now = 5001;
    ExpectEqual(std::wstring, label(5001), L"Alice  ");
    ExpectTrue(notify().desktop);
    ExpectTrue(notify().bell);
  }
}
} // namespace

int main() {
  TestMessageProvenance();
  TestBatchPreview();
  TestMessageSettings();
  TestFocusAndDelivery();
  TestReactionTargetAndDelivery();
  TestReactionProvenanceAndSettings();
  TestWhatsAppMuteNotificationEffects();
  TestWhatsAppTimedMuteNotificationEffects();
  TestWhatsAppAlertSnapshotAndDesktopGate();
  TestWhatsAppCachedMuteOnRestart();
}

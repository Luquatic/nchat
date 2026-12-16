// test013.cpp - Chat history navigation and updates
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include <limits>

#include "uichathistory.h"
#include "unittest.h"

static ChatMessage Message(const std::string& p_Id, int64_t p_Time)
{
  ChatMessage message;
  message.id = p_Id;
  message.timeSent = p_Time;
  return message;
}

static void TestSelectionMovesWithinViewportAndThenScrolls()
{
  UiChatHistory history;
  history.Update({ Message("oldest", 1), Message("middle", 2), Message("newest", 3) }, true);
  history.SelectViewport();

  history.SelectOlder(2);
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, true).message->id, "newest");
  unittest::ExpectEqual(std::string, history.SelectedMessage()->id, "middle");
  unittest::ExpectEqual(bool, history.VisibleMessage(1, true).selected, true);

  history.SelectOlder(2);
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, true).message->id, "middle");
  unittest::ExpectEqual(std::string, history.SelectedMessage()->id, "oldest");

  unittest::ExpectEqual(bool, history.SelectNewer(), true);
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, true).message->id, "middle");
  unittest::ExpectEqual(bool, history.SelectNewer(), true);
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, true).message->id, "newest");
  unittest::ExpectEqual(std::string, history.SelectedMessage()->id, "newest");
  unittest::ExpectEqual(bool, history.SelectNewer(), false);
}

static void TestUpdatesKeepAnchorAndSelectionByIdentity()
{
  UiChatHistory history;
  history.Update({ Message("oldest", 1), Message("anchor", 2), Message("newest", 3) }, true);
  history.SelectViewport();
  history.SelectOlder(1);
  history.SelectOlder(2);
  history.Update({ Message("incoming", 8), Message("newest", 0), Message("oldest", 3) }, true);

  unittest::ExpectEqual(std::string, history.VisibleMessage(0, true).message->id, "anchor");
  unittest::ExpectEqual(std::string, history.SelectedMessage()->id, "oldest");
  unittest::ExpectEqual(std::string, history.VisibleMessage(1, true).message->id, "newest");
  unittest::ExpectTrue(history.VisibleMessage(2, true).message == nullptr);

  history.GoToNewest();
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, false).message->id, "incoming");
  unittest::ExpectEqual(std::string, history.VisibleMessage(1, false).message->id, "oldest");
  unittest::ExpectEqual(std::string, history.VisibleMessage(2, false).message->id, "anchor");
  unittest::ExpectEqual(std::string, history.VisibleMessage(3, false).message->id, "newest");
  unittest::ExpectTrue(history.VisibleMessage(4, false).message == nullptr);
}

static void TestLiveViewportFollowsNewMessagesWhileSelectionStaysOnItsMessage()
{
  UiChatHistory history;
  history.Update({ Message("selected", 1) }, true);
  history.SelectViewport();

  const std::vector<ChatMessage> batch = {
    Message("received", 2), Message("selected", 1), Message("received", 3)
  };
  const auto inserted = history.Update(batch, true);
  unittest::ExpectEqual(size_t, inserted.size(), 1);
  unittest::ExpectEqual(std::string, inserted.front()->id, "received");
  unittest::ExpectEqual(int64_t, inserted.front()->timeSent, 2);
  unittest::ExpectEqual(int64_t, history.VisibleMessage(0, true).message->timeSent, 3);
  unittest::ExpectEqual(std::string, history.VisibleMessage(1, true).message->id, "selected");
  unittest::ExpectTrue(history.VisibleMessage(1, true).selected);
  unittest::ExpectTrue(history.VisibleMessage(2, true).message == nullptr);
}

static void TestLocalMessageKeepsViewportAtNewestMessage()
{
  UiChatHistory history;
  history.Update({ Message("image", 1) }, true);
  history.SelectViewport();
  history.Update({ Message("description", 2) }, false, UiChatHistory::ViewportAnchor::KeepMessage);
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, true).message->id, "image");
  unittest::ExpectTrue(history.VisibleMessage(0, true).selected);
  unittest::ExpectEqual(std::string, history.NewestMessage()->id, "description");
}

static void TestPagesReturnToPreviousViewports()
{
  UiChatHistory history;
  history.Update({ Message("a", 5), Message("b", 4), Message("c", 3), Message("d", 2),
                   Message("e", 1) }, true);
  unittest::ExpectTrue(history.PageOlder(3));
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, false).message->id, "d");
  unittest::ExpectTrue(history.PageOlder(3));
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, false).message->id, "e");
  unittest::ExpectFalse(history.PageOlder(3));
  unittest::ExpectTrue(history.PageNewer());
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, false).message->id, "d");
  unittest::ExpectTrue(history.PageNewer());
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, false).message->id, "a");
  unittest::ExpectFalse(history.PageNewer());

  unittest::ExpectTrue(history.GoToOldest());
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, false).message->id, "e");
  unittest::ExpectTrue(history.PageNewer());
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, false).message->id, "d");
  history.GoToNewest();
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, false).message->id, "a");
  unittest::ExpectFalse(history.PageNewer());

  unittest::ExpectTrue(history.PositionOn("c"));
  unittest::ExpectEqual(std::string, history.SelectedMessage()->id, "c");
  unittest::ExpectTrue(history.VisibleMessage(0, true).selected);
  unittest::ExpectFalse(history.PositionOn("missing"));
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, true).message->id, "c");
  unittest::ExpectTrue(history.PageNewer());
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, false).message->id, "a");
}

static void TestRequestsFollowLoadedSequenceAndResetIndependently()
{
  UiChatHistories histories;
  UiChatHistory& history = histories.Get("profile", "chat");
  UiChatHistory& otherChat = histories.Get("profile", "other");
  UiChatHistory& otherProfile = histories.Get("other", "chat");
  const auto initial = history.RequestOlder(3, false, false);
  unittest::ExpectEqual(std::string, initial.fromId, "");
  unittest::ExpectEqual(int, initial.limit, 4);
  unittest::ExpectEqual(int, history.RequestOlder(3, false, false).limit, 0);

  history.Update({ Message("a", 5), Message("b", 4), Message("c", 3), Message("edge", 2) }, true);
  history.Update({ Message("lookup-only", 1) }, false);
  unittest::ExpectEqual(int, history.RequestOlder(3, false, false).limit, 0);
  history.SelectViewport();
  history.SelectOlder(2);
  const auto more = history.RequestOlder(3, true, false);
  unittest::ExpectEqual(std::string, more.fromId, "edge");
  unittest::ExpectEqual(int, more.limit, 1);
  unittest::ExpectEqual(int, history.RequestOlder(3, true, false).limit, 0);

  const auto home = history.RequestHomeCache();
  unittest::ExpectEqual(std::string, home.fromId, "a");
  unittest::ExpectEqual(int, home.limit, std::numeric_limits<int>::max());
  unittest::ExpectEqual(int, history.RequestHomeCache().limit, 0);
  unittest::ExpectFalse(history.AdvanceHomeFetch(1));
  unittest::ExpectTrue(history.AdvanceHomeFetch(2));
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, false).message->id, "lookup-only");

  otherChat.Update({ Message("other chat", 1), Message("newer in other chat", 2) }, true);
  otherChat.PageOlder(1);
  otherProfile.Update({ Message("other profile", 1) }, true);
  otherProfile.SelectViewport();
  unittest::ExpectTrue(histories.Reset("profile", "chat"));
  UiChatHistory& reset = histories.Get("profile", "chat");
  unittest::ExpectTrue(reset.Empty());
  unittest::ExpectFalse(reset.PageNewer());
  unittest::ExpectTrue(reset.SelectedMessage() == nullptr);
  const auto reloaded = reset.RequestOlder(3, false, false);
  unittest::ExpectEqual(std::string, reloaded.fromId, "");
  unittest::ExpectEqual(int, reloaded.limit, 4);
  unittest::ExpectEqual(int, reset.RequestHomeCache().limit, std::numeric_limits<int>::max());
  unittest::ExpectEqual(std::string, otherChat.VisibleMessage(0, false).message->id, "other chat");
  unittest::ExpectEqual(std::string, otherProfile.SelectedMessage()->id, "other profile");

  reset.Update({ Message("reloaded", 6) }, true);
  unittest::ExpectEqual(std::string, reset.VisibleMessage(0, false).message->id, "reloaded");
  unittest::ExpectEqual(int, reset.RequestOlder(3, false, true).limit, 8);
}

static void TestDeletionAdjustsSelectionAndClampsEmptyHistory()
{
  UiChatHistory history;
  unittest::ExpectFalse(history.SelectNewer());
  history.SelectOlder(1);
  unittest::ExpectTrue(history.VisibleMessage(0, true).message == nullptr);
  history.Update({ Message("a", 3), Message("b", 2), Message("c", 1) }, true);
  history.PositionOn("b");
  history.Delete("a");
  unittest::ExpectEqual(std::string, history.VisibleMessage(0, true).message->id, "b");
  unittest::ExpectTrue(history.VisibleMessage(0, true).selected);
  history.Delete("b");
  unittest::ExpectEqual(std::string, history.SelectedMessage()->id, "c");
  history.Delete("c");
  unittest::ExpectTrue(history.Empty());
  unittest::ExpectTrue(history.SelectedMessage() == nullptr);
  unittest::ExpectFalse(history.SelectNewer());
  unittest::ExpectFalse(history.PageNewer());
}

int main()
{
  TestSelectionMovesWithinViewportAndThenScrolls();
  TestUpdatesKeepAnchorAndSelectionByIdentity();
  TestLiveViewportFollowsNewMessagesWhileSelectionStaysOnItsMessage();
  TestLocalMessageKeepsViewportAtNewestMessage();
  TestPagesReturnToPreviousViewports();
  TestRequestsFollowLoadedSequenceAndResetIndependently();
  TestDeletionAdjustsSelectionAndClampsEmptyHistory();
}

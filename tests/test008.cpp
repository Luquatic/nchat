// test008.cpp - Focused chat sidebar navigation
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include <iostream>
#include <string>
#include <vector>

#include "uichatnavigation.h"
#include "uilistlayout.h"

#include "unittest.h"

static UiChatListItem Item(const std::string &p_ChatId,
                           const std::string &p_Name) {
  return UiChatListItem{"profile", p_ChatId, p_Name, ""};
}

static void TestFuzzyRankingRewardsContiguousMatches() {
  const std::vector<UiChatListItem> items = {Item("gapped", "a---b---c"),
                                             Item("contiguous", "abc")};

  const std::vector<UiChatListItem> ranked = UiChatFilter::Rank(items, L"abc");

  unittest::ExpectEqual(size_t, ranked.size(), 2);
  unittest::ExpectEqual(std::string, ranked[0].chatId, "contiguous");
}

static void TestFuzzyRankingRewardsWordBoundaries() {
  const std::vector<UiChatListItem> items = {Item("inside", "fizzbuzz"),
                                             Item("boundary", "foo bar")};

  const std::vector<UiChatListItem> ranked = UiChatFilter::Rank(items, L"fb");

  unittest::ExpectEqual(std::string, ranked[0].chatId, "boundary");
}

static void TestFuzzyRankingPreservesEqualScoreOrder() {
  const std::vector<UiChatListItem> items = {Item("first", "zeta"),
                                             Item("second", "zulu")};

  const std::vector<UiChatListItem> ranked = UiChatFilter::Rank(items, L"z");

  unittest::ExpectEqual(std::string, ranked[0].chatId, "first");
  unittest::ExpectEqual(std::string, ranked[1].chatId, "second");
}

static void TestFuzzyRankingFoldsUnicodeAndRejectsNonMatches() {
  const std::vector<UiChatListItem> items = {Item("match", "Elodie"),
                                             Item("accented", "Élodie"),
                                             Item("miss", "Alice")};

  const std::vector<UiChatListItem> ranked = UiChatFilter::Rank(items, L"elo");

  unittest::ExpectEqual(size_t, ranked.size(), 2);
  unittest::ExpectEqual(std::string, ranked[0].chatId, "match");
  unittest::ExpectEqual(std::string, ranked[1].chatId, "accented");
}

static void TestEmptyQueryPreservesInputOrder() {
  const std::vector<UiChatListItem> items = {Item("one", "Zulu"),
                                             Item("two", "Alpha")};

  const std::vector<UiChatListItem> ranked = UiChatFilter::Rank(items, L"");

  unittest::ExpectEqual(std::string, ranked[0].chatId, "one");
  unittest::ExpectEqual(std::string, ranked[1].chatId, "two");
}

static void TestNavigationMovesAndClamps() {
  const std::vector<UiChatListItem> items = {
      Item("one", "One"), Item("two", "Two"), Item("three", "Three")};
  UiChatNavigation navigation;

  navigation.Focus(items, "profile", "two");
  navigation.Move(items, "profile", "two", 5);
  unittest::ExpectEqual(std::string, navigation.GetCandidate().chatId, "three");
  navigation.Move(items, "profile", "two", -5);
  unittest::ExpectEqual(std::string, navigation.GetCandidate().chatId, "one");
}

static void TestNavigationFilterTransitions() {
  const std::vector<UiChatListItem> items = {Item("alice", "Alice"),
                                             Item("bob", "Bob")};
  UiChatNavigation navigation;

  navigation.Focus(items, "profile", "alice");
  navigation.BeginFilter();
  navigation.AppendFilter(items, "profile", "alice", L'b');

  unittest::ExpectTrue(navigation.IsFiltering());
  unittest::ExpectEqual(std::wstring, navigation.GetQuery(), L"b");
  unittest::ExpectEqual(std::string, navigation.GetCandidate().chatId, "bob");

  navigation.EndFilter();
  unittest::ExpectTrue(navigation.IsFocused());
  unittest::ExpectFalse(navigation.IsFiltering());
  unittest::ExpectEqual(std::wstring, navigation.GetQuery(), L"b");

  navigation.ClearFilter(items, "profile", "alice");
  unittest::ExpectEqual(std::wstring, navigation.GetQuery(), L"");
  unittest::ExpectEqual(std::string, navigation.GetCandidate().chatId, "bob");
}

static void TestNavigationAppendsPastedFilter() {
  const std::vector<UiChatListItem> items = {Item("alice", "Alice"),
                                             Item("bob", "Bob")};
  UiChatNavigation navigation;
  navigation.Focus(items, "profile", "alice");
  navigation.BeginFilter();
  navigation.AppendFilter(items, "profile", "alice", L"bo");
  unittest::ExpectEqual(std::wstring, navigation.GetQuery(), L"bo");
  unittest::ExpectEqual(std::string, navigation.GetCandidate().chatId, "bob");
}

static void TestNavigationRetainsCandidateAcrossReorder() {
  const std::vector<UiChatListItem> items = {Item("one", "One"),
                                             Item("two", "Two")};
  const std::vector<UiChatListItem> reordered = {Item("two", "Two"),
                                                 Item("one", "One")};
  UiChatNavigation navigation;

  navigation.Focus(items, "profile", "one");
  navigation.Move(items, "profile", "one", 1);
  navigation.Reconcile(reordered, "profile", "one");

  unittest::ExpectEqual(std::string, navigation.GetCandidate().chatId, "two");
}

static void TestNavigationFallsBackWhenCandidateDisappears() {
  const std::vector<UiChatListItem> items = {
      Item("one", "One"), Item("two", "Two"), Item("three", "Three")};
  const std::vector<UiChatListItem> removed = {Item("one", "One"),
                                               Item("three", "Three")};
  UiChatNavigation navigation;

  navigation.Focus(items, "profile", "one");
  navigation.Move(items, "profile", "one", 1);
  navigation.Reconcile(removed, "profile", "one");

  unittest::ExpectEqual(std::string, navigation.GetCandidate().chatId, "one");
}

static void TestNavigationHandlesNoMatches() {
  const std::vector<UiChatListItem> items = {Item("one", "One")};
  UiChatNavigation navigation;

  navigation.Focus(items, "profile", "one");
  navigation.BeginFilter();
  navigation.AppendFilter(items, "profile", "one", L'z');

  unittest::ExpectFalse(navigation.HasCandidate());
  unittest::ExpectEqual(size_t, navigation.GetVisibleItems().size(), 0);
}

static void TestEscapeUnwindsFilterThenFocus() {
  const std::vector<UiChatListItem> items = {Item("alice", "Alice"),
                                             Item("bob", "Bob")};
  UiChatNavigation navigation;

  navigation.Focus(items, "profile", "alice");
  navigation.BeginFilter();
  navigation.AppendFilter(items, "profile", "alice", L'b');

  navigation.Escape(items, "profile", "alice");
  unittest::ExpectTrue(navigation.IsFocused());
  unittest::ExpectFalse(navigation.IsFiltering());
  unittest::ExpectEqual(std::wstring, navigation.GetQuery(), L"b");

  navigation.Escape(items, "profile", "alice");
  unittest::ExpectTrue(navigation.IsFocused());
  unittest::ExpectEqual(std::wstring, navigation.GetQuery(), L"");

  navigation.Escape(items, "profile", "alice");
  unittest::ExpectFalse(navigation.IsFocused());
}

static void TestCancelImmediatelyClearsTransientState() {
  const std::vector<UiChatListItem> items = {Item("alice", "Alice")};
  UiChatNavigation navigation;

  navigation.Focus(items, "profile", "alice");
  navigation.BeginFilter();
  navigation.AppendFilter(items, "profile", "alice", L'a');
  navigation.Cancel();

  unittest::ExpectFalse(navigation.IsFocused());
  unittest::ExpectFalse(navigation.IsFiltering());
  unittest::ExpectFalse(navigation.HasCandidate());
  unittest::ExpectEqual(std::wstring, navigation.GetQuery(), L"");
}

static void TestRemovedChatSelectionHandlesEmptyAndClamps() {
  unittest::ExpectEqual(int, UiChatNavigation::ClampIndex(0, 2), -1);
  unittest::ExpectEqual(int, UiChatNavigation::ClampIndex(3, 5), 2);
  unittest::ExpectEqual(int, UiChatNavigation::ClampIndex(3, -1), 0);
}

static void TestListLayoutPreservesSidebarAndChatPane() {
  unittest::ExpectEqual(int, UiListLayout::VisibleWidth(20, 14), 14);
  unittest::ExpectEqual(int, UiListLayout::VisibleWidth(10, 14), 8);
  unittest::ExpectEqual(int, UiListLayout::VisibleWidth(5, 14), 3);
  unittest::ExpectEqual(int, UiListLayout::VisibleWidth(4, 14), 0);
  unittest::ExpectEqual(int, UiListLayout::VisibleWidth(20, 2), 0);
}

int main() {
  int rv = 0;
  try {
    TestFuzzyRankingRewardsContiguousMatches();
    TestFuzzyRankingRewardsWordBoundaries();
    TestFuzzyRankingPreservesEqualScoreOrder();
    TestFuzzyRankingFoldsUnicodeAndRejectsNonMatches();
    TestEmptyQueryPreservesInputOrder();
    TestNavigationMovesAndClamps();
    TestNavigationFilterTransitions();
    TestNavigationAppendsPastedFilter();
    TestNavigationRetainsCandidateAcrossReorder();
    TestNavigationFallsBackWhenCandidateDisappears();
    TestNavigationHandlesNoMatches();
    TestEscapeUnwindsFilterThenFocus();
    TestCancelImmediatelyClearsTransientState();
    TestRemovedChatSelectionHandlesEmptyAndClamps();
    TestListLayoutPreservesSidebarAndChatPane();
  } catch (const std::exception &ex) {
    std::cout << "exception: " << ex.what() << std::endl;
    rv = 1;
  }
  return rv;
}

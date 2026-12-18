// uimodel.h
//
// Copyright (c) 2019-2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "apputil.h"
#include "owned_mutex.h"
#include "protocol.h"
#include "uichathistory.h"
#include "uichatnavigation.h"
#include "uivimedit.h"

class UiChatMuteDialog;
class UiView;

namespace UiNotificationPolicy {
struct Context;
struct Effects;
} // namespace UiNotificationPolicy

class UiModel {
private:
  class Impl {
  public:
    Impl(UiModel *p_UiModel);
    virtual ~Impl();

    void Init();
    void Cleanup();

    void AnyUserKeyInput();
    void TerminalResize();
    void OnKeyDecreaseListWidth();
    void OnKeyIncreaseListWidth();
    void OnKeyToggleHelp();
    void OnKeyToggleList();
    void OnKeyToggleTop();
    void OnKeyToggleEmoji();
    void OnKeySendMsg();
    void SendMessage();
    void OnKeyOtherCommandsHelp();
    void EntryKeyHandler(wint_t p_Key);
    void VimKeyHandler(wint_t p_Key);
    void VimNormalKey(wint_t p_Key);
    void ResetVimPendingCommand();
    void ClearVimVisualSelection();
    void ClearVimVisualSelectionForChatChange();
    void SetVimInsertMode(bool p_Insert);
    bool GetVimInsertMode() const { return m_VimInsertMode; }
    bool GetVimMode() const { return m_VimMode; }
    bool GetVimVisual() const { return m_VimVisual; }
    int GetVimVisualAnchor() const { return m_VimVisualAnchor; }
    // Motion engine: returns target index for a motion; sets
    // p_Inclusive/p_Linewise. p_Valid=false means motion failed (e.g. find char
    // not found) — abort operator.
    int VimComputeMotion(wint_t p_Motion, wint_t p_FindChar, int p_Count,
                         bool &p_Inclusive, bool &p_Linewise, bool &p_Valid);
    bool VimIsMotionKey(wint_t p_Key);
    void VimApplyOperator(wint_t p_Op, int p_From, int p_To, bool p_Inclusive,
                          bool p_Linewise);
    void VimExpandLinewise(int &p_From, int &p_To);
    void VimHistoryDown();
    void VimHistoryUp();
    void SelectOlderMessage();
    void SelectNewerMessage();
    void VimRepeatLast(int p_Count);
    std::vector<UiChatListItem> GetChatListItems();
    void FocusChatNavigation();
    void OpenChatNavigationCandidate(bool p_RefreshCurrentChat);
    void ChatNavigationKeyHandler(wint_t p_Key);
    bool GetChatNavigationMuteTarget(UiChatListItem &p_Target, bool &p_Muted);
    bool IsChatNavigationCandidate(const UiChatListItem &p_Target) const;
    int DrawChatMuteBackground(const UiChatListItem &p_Target,
                              int p_PreviousRow, bool p_Resize);
    bool GetChatMuteState(const UiChatListItem &p_Target, bool &p_Muted);
    void SetChatMute(const UiChatListItem &p_Target,
                     SetChatMuteRequest::Choice p_Choice);
    bool SupportsChatMute(const std::string &p_ProfileId,
                          const std::string &p_ChatId);
    void CancelChatNavigation();
    bool GetChatNavigationFocused() const {
      return m_ChatNavigation.IsFocused();
    }
    bool GetChatNavigationFiltering() const {
      return m_ChatNavigation.IsFiltering();
    }
    std::wstring GetChatNavigationQuery() const {
      return m_ChatNavigation.GetQuery();
    }
    std::vector<UiChatListItem> GetChatNavigationVisibleItems();
    UiChatListItem GetChatNavigationCandidate() const {
      return m_ChatNavigation.GetCandidate();
    }
    void BeginVimEdit();
    void CommitVimEdit();
    void CommitAllVimEdits();
    void ResetVimEdit();
    void UndoVimEdit();
    std::wstring GetVimClipboardText();
    void SetTyping(const std::string &p_ProfileId, const std::string &p_ChatId,
                   bool p_IsTyping);

    void OnKeyNextChat();
    void OnKeyPrevChat();
    void OnKeyUnreadChat();
    void OnKeyPrevPage();
    void OnKeyNextPage();
    bool OnKeyHomeFetchCache();
    void OnKeyHomeFetchNext();
    void OnKeyEnd();
    void HomeFetchNext(const std::string &p_ProfileId,
                       const std::string &p_ChatId, int p_MsgCount);
    void MarkRead(const std::string &p_ProfileId, const std::string &p_ChatId,
                  const std::string &p_MsgId, bool p_WasUnread);
    void OnStatusUpdate(uint32_t p_Status);
    void DownloadAttachment(const std::string &p_ProfileId,
                            const std::string &p_ChatId,
                            const std::string &p_MsgId,
                            const std::string &p_FileId,
                            DownloadFileAction p_DownloadFileAction);
    void OnKeyDeleteMsg();
    void OnKeyDeleteChat();
    void OnKeyArchiveChat();
    void OnKeyPinChat();
    void OnKeyOpenMsg();
    bool GetMessageAttachmentPath(std::string &p_FilePath,
                                  DownloadFileAction p_DownloadFileAction);
    void OnKeyOpenAttachment(std::string p_FilePath = std::string());
    void OpenLink(const std::string &p_Url);
    void OpenAttachment(const std::string &p_Path);
    bool RunCommand(const std::string &p_Cmd, std::string *p_StdOut = nullptr);
    void RunProgram(const std::string &p_Cmd);
    void OnKeyOpenLink();
    std::string OnKeySaveAttachment(std::string p_FilePath = std::string());
    void TransferFile(const std::vector<std::string> &p_FilePaths);
    void InsertEmoji(const std::wstring &p_Emoji);
    void InsertText(const std::wstring &p_Text);
    void RequestGroupMembers(const std::string &p_ProfileId,
                             const std::string &p_ChatId);
    std::vector<std::string> GetGroupMembers(const std::string &p_ProfileId,
                                             const std::string &p_ChatId);
    bool GetChatInfoIsGroup(const std::string &p_ProfileId,
                            const std::string &p_ChatId);
    bool HasProtocolFeature(const std::string &p_ProfileId,
                            ProtocolFeature p_ProtocolFeature);
    std::string GetSendBlockedReason();
    std::string TakeSendFailedText();
    std::string TakeMuteFailedText();
    std::map<std::string, std::string>
    ParseMentions(const std::string &p_ProfileId, const std::string &p_ChatId,
                  const std::string &p_Text);
    void OpenCreateChat(const std::pair<std::string, std::string> &p_Chat);
    void FetchCachedMessage(const std::string &p_ProfileId,
                            const std::string &p_ChatId,
                            const std::string &p_MsgId);

    void MessageHandler(std::shared_ptr<ServiceMessage> p_ServiceMessage);
    void AddProtocol(std::shared_ptr<Protocol> p_Protocol);
    std::unordered_map<std::string, std::shared_ptr<Protocol>> GetProtocols();
    bool Process();
    void ProcessTimers();
    void RefreshExpiredChatMutes(int64_t p_Now);

    void StoreChatInfo(const std::string &p_ProfileId, ChatInfo p_ChatInfo,
                       bool p_Cached = false);
    void RefreshChatMute(ChatInfo &p_ChatInfo, int64_t p_Now);
    void UpdateChatInfoLastMessageTime(const std::string &p_ProfileId,
                                       const std::string &p_ChatId);
    void UpdateChatInfoIsUnread(const std::string &p_ProfileId,
                                const std::string &p_ChatId);
    std::string GetContactName(const std::string &p_ProfileId,
                               const std::string &p_ChatId);
    std::string GetContactNameIncludingSelf(const std::string &p_ProfileId,
                                            const std::string &p_ChatId);
    std::string GetContactListName(const std::string &p_ProfileId,
                                   const std::string &p_ChatId, bool p_AllowId,
                                   bool p_AllowAlias);
    std::string GetContactPhone(const std::string &p_ProfileId,
                                const std::string &p_ChatId);
    bool IsContactSelf(const std::string &p_ProfileId,
                       const std::string &p_ContactId);
    int64_t GetLastMessageTime(const std::string &p_ProfileId,
                               const std::string &p_ChatId);
    bool GetChatIsUnread(const std::string &p_ProfileId,
                         const std::string &p_ChatId);
    bool GetChatIsPinned(const std::string &p_ProfileId,
                         const std::string &p_ChatId);
    std::string GetChatStatus(const std::string &p_ProfileId,
                              const std::string &p_ChatId);

    std::wstring &GetEntryStr();
    int &GetEntryPos();

    std::vector<std::pair<std::string, std::string>> &GetChatVec();
    std::vector<std::pair<std::string, std::string>> &GetChatVecLock();
    std::unordered_map<std::string,
                       std::unordered_map<std::string, ContactInfo>>
    GetContactInfos();
    int64_t GetContactInfosUpdateTime();
    int64_t GetGroupMembersUpdateTime();
    std::pair<std::string, std::string> &GetCurrentChat();
    bool IsCurrentChat(const std::string &p_ProfileId,
                       const std::string &p_ChatId);
    int &GetCurrentChatIndex();

    UiChatHistory &CurrentHistory();

    void SetStatusOnline(const std::string &p_ProfileId, bool p_IsOnline);
    void RequestContacts();
    int GetScreenWidth();
    int GetScreenHeight();
    void SetRunning(bool p_Running);

    void SetSelectMessageActive(bool p_SelectMessageActive);
    bool GetSelectMessageActive();

    bool GetListDialogActive();
    void SetListDialogActive(bool p_ListDialogActive);

    bool GetFileListDialogActive();
    void SetFileListDialogActive(bool p_FileListDialogActive);

    bool GetMessageDialogActive();
    void SetMessageDialogActive(bool p_MessageDialogActive);

    bool GetEditMessageActive();
    void SetEditMessageActive(bool p_EditMessageActive);

    bool GetFindMessageActive();
    void SetFindMessageActive(bool p_FindMessageActive);

    void SetHelpOffset(int p_HelpOffset);
    int GetHelpOffset();

    bool GetEmojiEnabled();
    bool GetEmojiEnabledLock();
    void SetTerminalActive(bool p_TerminalActive);

    bool IsMultipleProfiles();
    std::string GetProfileDisplayName(const std::string &p_ProfileId);
    std::string GetProfileSuffix(const std::string &p_ProfileId);
    void GetAvailableEmojis(std::set<std::string> &p_AvailableEmojis,
                            bool &p_Pending);
    void OnKeyJumpQuoted();
    void OnKeyJumpPinned();
    void OnKeyPinMsg();

    void Draw();
    void ReinitView();
    void TerminalControlPause();
    void TerminalControlResume();

    void OnKeyQuit();
    void OnKeyExtEdit();
    void Cut();
    void Copy();
    void Paste();
    void PasteText(const std::string &p_Text);
    void OnKeyCancel();
    bool PreEditMsg(std::string &p_ProfileId, std::string &p_ChatId,
                    std::string &p_MsgId, std::string &p_MsgDialogText);
    void StartEditMsg(const std::string &p_ProfileId,
                      const std::string &p_ChatId, const std::string &p_MsgId);
    void OnKeySpell();
    void OnKeyExtCall();
    std::string PreExtCall();
    void StartExtCall(const std::string &p_Phone);

    void GotoChat(const std::pair<std::string, std::string> &p_Chat);
    bool PreReact(std::string &p_ProfileId, std::string &p_ChatId,
                  std::string &p_SenderId, std::string &p_MsgId,
                  std::string &p_SelfEmoji, bool &p_HasLimitedReactions);
    void SetReact(const std::string &p_ProfileId, const std::string &p_ChatId,
                  const std::string &p_SenderId, const std::string &p_MsgId,
                  const std::string &p_SelfEmoji, const std::string &p_Emoji);
    void Find(const std::string &p_FindText);
    void ForwardMessage(const std::pair<std::string, std::string> &p_Chat);
    void
    PerformForwardMessage(const std::pair<std::string, std::string> &p_Chat);
    bool IsProtocolUiControlActive();
    void HandleProtocolUiControlStart();
    void HandleProtocolUiControlEnd();
    bool AutoCompose();
    bool DescribeImage();

    static bool IsAttachmentDownloaded(const FileInfo &p_FileInfo);
    static bool IsAttachmentDownloadable(const FileInfo &p_FileInfo,
                                         bool p_AllowRetryFailed = false);
    static void SanitizeEntryStr(std::string &p_Str);

  private:
    void SortChats();
    void OnCurrentChatChanged();
    void RequestMessagesCurrentChat();
    void RequestMessagesNextChat();
    void RequestMessages(const std::string &p_ProfileId,
                         const std::string &p_ChatId);
    bool SendHistoryRequest(const std::string &p_ProfileId,
                            const std::string &p_ChatId,
                            const UiChatHistory::Request &p_Request);
    void RequestUserStatusCurrentChat();
    void RequestUserStatusNextChat();
    void RequestUserStatus(const std::pair<std::string, std::string> &p_Chat);
    void ProtocolSetCurrentChat();
    int GetHistoryLines();
    void UpdateList(bool p_ReconcileChatNavigation = true);
    void UpdateStatus();
    void UpdateHelp();
    void UpdateHistory();
    void UpdateEntry();
    void ReturnToNewestHistory();
    bool IsCurrentChatSet();
    bool SetCurrentChatIndexIfNotSet();
    bool IsDesktopNotifyEnabled();
    void DesktopNotify(const std::string &p_Name, const std::string &p_Text);
    UiNotificationPolicy::Context
    GetNotificationContext(const std::string &p_ProfileId,
                           const std::string &p_ChatId);
    void ApplyNotification(const UiNotificationPolicy::Effects &p_Effects);
    void SetHistoryInteraction(bool p_HistoryInteraction);
    std::string GetSelectedMessageText();
    void Clear();
    void SaveEditMessage();
    std::string EntryStrToSendStr(const std::wstring &p_EntryStr);
    void CallExternalEdit(const std::string &p_EditorCmd);
    const std::pair<std::string, std::string> &GetNextChat();
    void SendProtocolRequest(const std::string &p_ProfileId,
                             std::shared_ptr<RequestMessage> p_Request);
    std::string GetSelfId(const std::string &p_ProfileId);
    void Quit();
    void EntryConvertEmojiEnabled();
    void SetProtocolUiControl(const std::string &p_ProfileId,
                              bool &p_IsTakeControl);
    void PerformFindNext(const std::string &p_FindText);
    std::shared_ptr<FindMessageRequest> CreateFindMessageRequest();
    bool IsChatForceHidden(const std::string &p_ChatId);
    bool IsChatForceMuted(const std::string &p_ChatId);
    void AddQuoteFromSelectedMessage(ChatMessage &p_ChatMessage);
    void AddPendingSend(const std::string &p_ProfileId,
                        const std::string &p_ChatId,
                        const std::string &p_SendStr,
                        const std::wstring &p_EntryStr, bool p_IsCaption);
    void
    HandleSendResult(const std::string &p_ProfileId,
                     std::shared_ptr<SendMessageNotify> p_SendMessageNotify);

  private:
    bool m_Running = true;
    std::shared_ptr<UiView> m_View;
    int m_TermLines = 0;
    int m_TermCols = 0;

    std::unordered_map<std::string, std::shared_ptr<Protocol>> m_Protocols;

    std::unordered_map<std::string, std::unordered_set<std::string>> m_ChatSet;
    std::vector<std::pair<std::string, std::string>> m_ChatVec;
    std::unordered_map<std::string, std::unordered_map<std::string, ChatInfo>>
        m_ChatInfos;
    std::map<std::pair<std::string, std::string>, int64_t> m_PendingChatMutes;
    int64_t m_NextMuteExpiry = 0;
    std::unordered_map<std::string,
                       std::unordered_map<std::string, ContactInfo>>
        m_ContactInfos;
    int64_t m_ContactInfosUpdateTime = 0;
    std::unordered_map<std::string, int64_t> m_ConnectTime;
    int64_t m_LastSyncMessageTime = 0;

    std::pair<std::string, std::string> m_CurrentChat;
    int m_CurrentChatIndex = -1;
    static const std::pair<std::string, std::string> s_ChatNone;

    std::string m_EditMessageId;
    std::string m_ProtocolUiControl;

    UiChatHistories m_ChatHistories;

    std::unordered_map<std::string,
                       std::unordered_map<std::string, std::wstring>>
        m_EntryStr;
    std::unordered_map<std::string, std::unordered_map<std::string, int>>
        m_EntryPos;

    std::map<std::pair<std::string, std::string>, std::wstring>
        m_FailedDraftsDuringEdit;

    struct PendingSend {
      std::string chatId;
      std::string sendStr;
      std::wstring entryStr;
      bool isCaption = false;
    };
    std::unordered_map<std::string, std::vector<PendingSend>> m_PendingSends;
    std::vector<std::string> m_SendFailedChatNames;
    std::set<std::string> m_MuteFailedChatNames;

    std::unordered_map<std::string,
                       std::unordered_map<std::string, std::set<std::string>>>
        m_UsersTyping;
    std::unordered_map<std::string, std::unordered_map<std::string, bool>>
        m_UserOnline;
    std::unordered_map<std::string, std::unordered_map<std::string, int64_t>>
        m_UserTimeSeen;

    std::unordered_map<
        std::string, std::unordered_map<std::string, std::vector<std::string>>>
        m_GroupMembers;
    int64_t m_GroupMembersUpdateTime = 0;

    std::unordered_map<std::string,
                       std::unordered_map<std::string, std::set<std::string>>>
        m_AvailableReactions;
    std::unordered_map<std::string, std::unordered_map<std::string, bool>>
        m_AvailableReactionsPending;

    bool m_SelectMessageActive = false;
    bool m_ListDialogActive = false;
    bool m_FileListDialogActive = false;
    bool m_MessageDialogActive = false;
    bool m_EditMessageActive = false;
    bool m_FindMessageActive = false;

    bool m_TriggerTerminalBell = false;
    std::pair<std::string, std::string> m_HomeFetchChat;
    bool m_TerminalActive = true;
    bool m_HistoryInteraction = false;

    int m_HelpOffset = 0;

    bool m_VimMode = false;
    bool m_VimInsertMode = false;
    std::wstring m_VimInsertEscape;
    int m_VimInsertEscapeTimeoutMs = 0;
    int64_t m_VimInsertEscapeTimeMs = 0;
    std::string m_VimInsertEscapeProfileId;
    std::string m_VimInsertEscapeChatId;
    int m_VimInsertEscapePos = 0;
    wint_t m_VimPendingKey = 0; // pending operator: 'd' 'c' or 'y'
    bool m_VimPendingG = false; // awaiting the second 'g' in a motion
    wint_t m_VimPendingFind =
        0; // pending find: 'f' 'F' 't' 'T' (awaiting target char)
    wint_t m_VimPendingTextObj =
        0; // pending text-object prefix: 'i' or 'a' (awaiting object key)
    bool m_VimPendingReplace = false; // awaiting replacement char for 'r'
    int m_VimCount = 0;
    int m_VimOperatorCount = 1;
    bool m_VimVisual = false;         // visual mode active
    bool m_VimVisualLinewise = false; // V started visual in linewise mode
    int m_VimVisualAnchor = 0;        // selection anchor pos
    std::pair<std::string, std::string> m_VimVisualChat;
    std::wstring m_VimRegister;  // yank/delete register for p/P
    wint_t m_VimLastFindKey = 0; // for ; and ,
    wint_t m_VimLastFindChar = 0;
    UiVimEditHistory m_VimEditHistory;
    UiChatNavigation m_ChatNavigation;
    bool m_ChatNavigationPendingG = false;
    // Last-change record for '.' repeat (normal-mode mutations only — never
    // c/s/i/a/o etc.)
    struct VimLastChange {
      wint_t kind = 0; // 'x' 'X' 'C' 'D' 'Y' '~' 'p' 'P' 'r' 'c' 'd' 'y'
      int count = 1;
      wint_t replaceChar = 0; // for kind='r'
      wint_t motion =
          0; // for kind='d'/'y' with motion (0 if text-object or linewise)
      wint_t findChar = 0;      // for motion in {f,F,t,T}
      bool linewise = false;    // for dd/yy
      wint_t textObjPrefix = 0; // 'i' or 'a' if text-object change
      wint_t textObjKind = 0;   // 'w','s','p','"','(',...
    } m_VimLast;
  };

public:
  // Methods acquiring model mutex as needed (intended for main, Ui, Ui*Dialog
  // classes)
  UiModel();
  virtual ~UiModel();
  void Init();
  void Cleanup();
  void ReinitView();

  void AddProtocol(std::shared_ptr<Protocol> p_Protocol);
  std::unordered_map<std::string, std::shared_ptr<Protocol>> GetProtocols();
  bool IsMultipleProfiles();
  std::string GetProfileSuffix(const std::string &p_ProfileId);

  void Draw();
  void KeyHandler(wint_t p_Key);
  void MessageHandler(std::shared_ptr<ServiceMessage> p_ServiceMessage);
  bool Process();
  void RequestContacts();
  int GetScreenWidth();
  int GetScreenHeight();

  void GetAvailableEmojis(std::set<std::string> &p_AvailableEmojis,
                          bool &p_Pending);
  std::vector<std::pair<std::string, std::string>> GetChatVec();
  std::string GetContactListName(const std::string &p_ProfileId,
                                 const std::string &p_ChatId, bool p_AllowId,
                                 bool p_AllowAlias);
  bool IsContactSelf(const std::string &p_ProfileId,
                     const std::string &p_ContactId);
  std::unordered_map<std::string, std::unordered_map<std::string, ContactInfo>>
  GetContactInfos();
  std::string GetProfileDisplayName(const std::string &p_ProfileId);

  int64_t GetContactInfosUpdateTime();
  int64_t GetGroupMembersUpdateTime();
  void RequestGroupMembers(const std::string &p_ProfileId,
                           const std::string &p_ChatId);
  std::vector<std::string> GetGroupMembers(const std::string &p_ProfileId,
                                           const std::string &p_ChatId);
  bool GetEmojiEnabled();
  int GetHelpOffset();
  void SetHelpOffset(int p_HelpOffset);
  void SetMessageDialogActive(bool p_MessageDialogActive);
  void SetListDialogActive(bool p_ListDialogActive);
  void SetFileListDialogActive(bool p_FileListDialogActive);
  void SetStatusOnline(const std::string &p_ProfileId, bool p_IsOnline);
  void SetTerminalActive(bool p_TerminalActive);

  // Locked methods require caller to hold model mutex (intended for Ui*View
  // classes)
  bool GetChatIsUnreadLocked(const std::string &p_ProfileId,
                             const std::string &p_ChatId);
  bool GetChatIsPinnedLocked(const std::string &p_ProfileId,
                             const std::string &p_ChatId);
  std::string GetChatStatusLocked(const std::string &p_ProfileId,
                                  const std::string &p_ChatId);
  std::vector<UiChatListItem> GetChatListItemsLocked();
  std::string GetContactListNameLocked(const std::string &p_ProfileId,
                                       const std::string &p_ChatId,
                                       bool p_AllowId, bool p_AllowAlias);
  std::string GetContactNameLocked(const std::string &p_ProfileId,
                                   const std::string &p_ChatId);
  std::string GetContactPhoneLocked(const std::string &p_ProfileId,
                                    const std::string &p_ChatId);
  int GetCurrentChatIndexLocked();
  std::pair<std::string, std::string> &GetCurrentChatLocked();
  bool GetEditMessageActiveLocked();
  bool GetEmojiEnabledLocked();
  int GetEntryPosLocked();
  std::wstring GetEntryStrLocked();
  bool GetVimInsertModeLocked();
  bool GetVimModeLocked();
  bool GetVimVisualLocked();
  int GetVimVisualAnchorLocked();
  bool GetChatNavigationFocusedLocked();
  bool GetChatNavigationFilteringLocked();
  std::wstring GetChatNavigationQueryLocked();
  std::vector<UiChatListItem> GetChatNavigationVisibleItemsLocked();
  UiChatListItem GetChatNavigationCandidateLocked();
  int GetHelpOffsetLocked();
  int64_t GetLastMessageTimeLocked(const std::string &p_ProfileId,
                                   const std::string &p_ChatId);
  bool GetListDialogActiveLocked();
  bool GetFileListDialogActiveLocked();
  bool GetMessageDialogActiveLocked();
  const UiChatHistory &GetCurrentHistoryLocked();
  std::string GetProfileDisplayNameLocked(const std::string &p_ProfileId);
  std::string GetProfileSuffixLocked(const std::string &p_ProfileId);
  bool GetSelectMessageActiveLocked();

  void DownloadAttachmentLocked(const std::string &p_ProfileId,
                                const std::string &p_ChatId,
                                const std::string &p_MsgId,
                                const std::string &p_FileId,
                                DownloadFileAction p_DownloadFileAction);
  void FetchCachedMessageLocked(const std::string &p_ProfileId,
                                const std::string &p_ChatId,
                                const std::string &p_MsgId);
  bool IsMultipleProfilesLocked();
  void MarkReadLocked(const std::string &p_ProfileId,
                      const std::string &p_ChatId, const std::string &p_MsgId,
                      bool p_WasUnread);
  void OnStatusUpdateLocked(uint32_t p_Status);

  // Static methods
  static bool IsAttachmentDownloaded(const FileInfo &p_FileInfo);
  static bool IsAttachmentDownloadable(const FileInfo &p_FileInfo,
                                       bool p_AllowRetryFailed = false);

private:
  friend class UiChatMuteDialog;
  int DrawChatMuteBackground(const UiChatListItem &p_Target, int p_PreviousRow,
                            bool p_Resize);

  // Encapsulate class data in a nested class using OImpl (Object
  // Implementation, non-opaque variant of PImpl avoiding pointer indirection)
  // for clear separation of internal data access (where ownership of mutex can
  // be assumed) and external interface (managing mutex).
  inline Impl &GetImpl() {
#ifndef NCHAT_BUILD_RELEASE
    nc_assert(m_ModelMutex.owns_lock());
#endif
    return m_Impl;
  }

  void OnKeyGotoChat();
  void OnKeyChatMute();
  std::vector<std::string> SelectFile();
  void OnKeyTransfer();
  void OnKeySelectEmoji();
  void OnKeySelectSkinTone();
  void OnKeySelectContact();
  void OnKeyReact();
  void OnKeyFind();
  void OnKeyFindNext();
  void OnKeyForwardMsg();
  bool MessageDialog(const std::string &p_Title, const std::string &p_Text,
                     float p_WReq, float p_HReq);
  void OnKeySendMsg();
  void OnKeyDeleteMsg();
  void OnKeyDeleteChat();
  void OnKeyArchiveChat();
  void OnKeyPin();
  void OnKeySaveAttachment();
  void OnKeyEditMsg();
  void OnKeyQuit();
  void OnKeyExtCall();
  void OnKeyAutoCompose();
  void OnKeyDescribeImage();
  void OnKeySelectMention();
  void OnKeyCut();
  void OnKeyCopy();
  void OnKeyPaste();
  void OnTerminalPaste();
  void SendPastedImage(const std::string &p_Path, uint64_t p_PasteContext = 0);
  static std::string PastedImagePath(const std::string &p_Extension);

private:
  Impl m_Impl;
  owned_mutex m_ModelMutex;

  std::string m_FindText;
};

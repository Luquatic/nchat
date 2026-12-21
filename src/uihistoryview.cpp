// uihistoryview.cpp
//
// Copyright (c) 2019-2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uihistoryview.h"

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <regex>
#include <vector>

#include "appconfig.h"
#include "apputil.h"
#include "fileutil.h"
#include "log.h"
#include "protocolutil.h"
#include "strutil.h"
#include "sysutil.h"
#include "timeutil.h"
#include "uicolorconfig.h"
#include "uiconfig.h"
#include "uidrawutil.h"
#include "uimodel.h"

UiHistoryView::UiHistoryView(const UiViewParams &p_Params)
    : UiViewBase(p_Params) {
  if (m_Enabled) {
    int hpad = (m_X == 0) ? 0 : 1;
    int vpad = 1;
    int paddedY = m_Y + vpad;
    int paddedX = m_X + hpad;
    m_PaddedH = m_H - (vpad * 2);
    m_PaddedW = m_W - (hpad * 2);
    if ((m_PaddedH > 0) && (m_PaddedW > 0)) {
      m_PaddedWin = newwin(m_PaddedH, m_PaddedW, paddedY, paddedX);
    }
    if (m_PaddedWin == nullptr) {
      delwin(m_Win);
      m_Win = nullptr;
      m_Enabled = false;
      return;
    }

    static int attributeTextNormal =
        UiColorConfig::GetAttribute("history_text_attr");
    static int colorPairTextRecv =
        UiColorConfig::GetColorPair("history_text_recv_color");
    werase(m_Win);
    wbkgd(m_Win, attributeTextNormal | colorPairTextRecv | ' ');
    wnoutrefresh(m_Win);
  }
}

UiHistoryView::~UiHistoryView() {
  if (m_PaddedWin != nullptr) {
    if (m_PresentedImages)
      clearok(curscr, true);
    delwin(m_PaddedWin);
    m_PaddedWin = nullptr;
  }
}

void UiHistoryView::Draw(bool p_PresentImages) {
  if (!m_Enabled || !m_Dirty)
    return;
  m_Dirty = false;

  curs_set(0);

  static int colorPairTextSent =
      UiColorConfig::GetColorPair("history_text_sent_color");
  static int colorPairTextRecv =
      UiColorConfig::GetColorPair("history_text_recv_color");
  static int colorPairTextQuoted =
      UiColorConfig::GetColorPair("history_text_quoted_color");
  static int colorPairTextReaction =
      UiColorConfig::GetColorPair("history_text_reaction_color");
  static int colorPairTextAttachment =
      UiColorConfig::GetColorPair("history_text_attachment_color");
  static int attributeTextNormal =
      UiColorConfig::GetAttribute("history_text_attr");
  static int attributeTextSelected =
      UiColorConfig::GetAttribute("history_text_attr_selected");
  static bool hasColorTextSelected =
      UiColorConfig::HasColor("history_text_color_selected");
  static int colorPairTextSelected =
      hasColorTextSelected
          ? UiColorConfig::GetColorPair("history_text_color_selected")
          : 0;

  static int colorPairNameSent =
      UiColorConfig::GetColorPair("history_name_sent_color");
  static int colorPairNameRecv =
      UiColorConfig::GetColorPair("history_name_recv_color");
  static int attributeNameNormal =
      UiColorConfig::GetAttribute("history_name_attr");
  static int attributeNameSelected =
      UiColorConfig::GetAttribute("history_name_attr_selected");

  static std::wstring attachmentIndicator =
      StrUtil::ToWString(UiConfig::GetStr("attachment_indicator") + " ");
  static std::wstring quoteIndicator = L"> ";

  std::pair<std::string, std::string> &currentChat =
      m_Model->GetCurrentChatLocked();
  const bool emojiEnabled = m_Model->GetEmojiEnabledLocked();
  static const bool developerMode = AppUtil::GetDeveloperMode();

  UiChatHistory &history = m_Model->GetCurrentHistoryLocked();
  const bool selectionActive = m_Model->GetSelectMessageActiveLocked();
  if (selectionActive)
    history.IncludeNewerSelection();
  const int selectedIndex =
      selectionActive ? history.GetSelectionViewportOffset() : -1;

  werase(m_PaddedWin);
  wbkgd(m_PaddedWin, attributeTextNormal | colorPairTextRecv | ' ');

  struct MessageLayout {
    const ChatMessage *message;
    bool selected;
    std::vector<std::wstring> lines;
    bool hasReaction;
    bool hasPhoto;
    const ImageData *image;

    // Include the header and the separator between messages.
    int Height() const { return 2 + lines.size() + (image ? image->rows : 0); }
  };
  std::deque<MessageLayout> messages;
  int usedRows = 0;
  int viewportShift = 0;
  const int maxContentWidth = std::max((m_PaddedW * 7) / 10, 1);
  const int maxMessageLines = m_PaddedH - 1;

  struct ImagePlacement {
    const ImageData *image;
    int y;
    int x;
  };
  std::vector<ImagePlacement> imagePlacements;

  for (int index = 0;; ++index) {
    const UiChatHistory::VisibleEntry entry =
        history.VisibleMessage(index, selectionActive);
    if (!entry.message)
      break;

    const bool isSelectedMessage = entry.selected;
    const ChatMessage &msg = *entry.message;

    std::vector<std::wstring> wlines;
    if (!msg.text.empty()) {
      std::string text = msg.text;
      StrUtil::SanitizeMessageStr(text);
      if (!emojiEnabled) {
        text = StrUtil::Textize(text);
      }

      wlines = StrUtil::WordWrap(StrUtil::ToWString(text), maxContentWidth,
                                 false, false, false, 2);
    }

    // Quoted message
    if (!msg.quotedId.empty()) {
      std::string quotedText;
      const ChatMessage *quoted = history.FindMessage(msg.quotedId);
      if (quoted) {
        if (!quoted->text.empty()) {
          quotedText = StrUtil::Split(quoted->text, '\n').at(0);
          if (!emojiEnabled) {
            quotedText = StrUtil::Textize(quotedText);
          }
        } else if (!quoted->fileInfo.empty()) {
          FileInfo fileInfo = ProtocolUtil::FileInfoFromHex(quoted->fileInfo);
          quotedText = FileUtil::BaseName(fileInfo.filePath);
        }
      } else {
        m_Model->FetchCachedMessageLocked(currentChat.first, currentChat.second,
                                          msg.quotedId);
        quotedText = "";
      }

      int maxQuoteLen = maxContentWidth - 3;
      std::wstring quote = quoteIndicator + StrUtil::ToWString(quotedText);
      if (StrUtil::WStringWidth(quote) > maxQuoteLen) {
        quote = StrUtil::TrimPadWString(quote, maxQuoteLen) + L"...";
      }

      wlines.insert(wlines.begin(), quote);
    }

    // File attachment
    FileInfo fileInfo;
    const bool hasAttachment = !msg.fileInfo.empty();
    bool hasPhoto = false;
    if (hasAttachment) {
      fileInfo = ProtocolUtil::FileInfoFromHex(msg.fileInfo);
      static const std::set<std::string> imageExtensions = {
          ".avif", ".bmp", ".gif", ".heic", ".heif", ".jpeg",
          ".jpg",  ".png", ".tif", ".tiff", ".webp"};
      const std::string fileExtension =
          StrUtil::ToLower(FileUtil::GetFileExt(fileInfo.filePath));
      hasPhoto = (fileInfo.fileType.rfind("image/", 0) == 0) ||
                 imageExtensions.count(fileExtension);

      // special case handling selection-triggered download, and handling
      // cache's old setting
      static const bool isAttachmentPrefetchAll =
          (AppConfig::GetNum("attachment_prefetch") == AttachmentPrefetchAll);
      static const bool isAttachmentPrefetchSelected =
          (AppConfig::GetNum("attachment_prefetch") ==
           AttachmentPrefetchSelected);
      if (hasPhoto || isAttachmentPrefetchAll ||
          (isSelectedMessage && isAttachmentPrefetchSelected)) {
        if (!UiModel::IsAttachmentDownloaded(fileInfo) &&
            UiModel::IsAttachmentDownloadable(fileInfo)) {
          m_Model->DownloadAttachmentLocked(
              currentChat.first, currentChat.second, msg.id, fileInfo.fileId,
              DownloadFileActionNone);
          fileInfo = ProtocolUtil::FileInfoFromHex(msg.fileInfo);
        }
      }

      std::string fileName = FileUtil::BaseName(fileInfo.filePath);
      std::string fileStatus;
      if (fileInfo.fileStatus == FileStatusNone) {
        // should not happen
        static const std::string statusNone = " -";
        fileStatus = statusNone;
      } else if (fileInfo.fileStatus == FileStatusNotDownloaded) {
        static const std::string statusNotDownloaded =
            " " + UiConfig::GetStr("downloadable_indicator");
        fileStatus = statusNotDownloaded;
      } else if (fileInfo.fileStatus == FileStatusDownloaded) {
        static const std::string statusDownloaded = "";
        fileStatus = statusDownloaded;
      } else if (fileInfo.fileStatus == FileStatusDownloading) {
        static const std::string statusDownloading =
            " " + UiConfig::GetStr("syncing_indicator");
        fileStatus = statusDownloading;
      } else if (fileInfo.fileStatus == FileStatusDownloadFailed) {
        static const std::string statusDownloadFailed =
            " " + UiConfig::GetStr("failed_indicator");
        fileStatus = statusDownloadFailed;
      }

      std::wstring fileStr =
          attachmentIndicator + StrUtil::ToWString(fileName + fileStatus);
      wlines.insert(wlines.begin(), fileStr);
    }

    // Reactions
    bool hasReaction = false;
    static bool reactionsEnabled = UiConfig::GetBool("reactions_enabled");
    if (reactionsEnabled) {
      std::string selfEmoji;
      auto sit = msg.reactions.senderEmojis.find(s_ReactionsSelfId);
      if (sit != msg.reactions.senderEmojis.end()) {
        selfEmoji = sit->second;
      }

      // Allow also if we have self emoji, even if not yet consolidated into
      // count
      if (!msg.reactions.emojiCounts.empty() || !selfEmoji.empty()) {
        bool foundSelf = false;
        std::string reactionsText;
        std::multimap<float, std::string> emojiCountsSorted;
        for (const auto &emojiCount : msg.reactions.emojiCounts) {
          float count = emojiCount.second;
          if (emojiCount.first == selfEmoji) {
            count += 0.1; // for equal count, prioritize own selected reaction
            foundSelf = true;
          }

          emojiCountsSorted.insert(std::make_pair(count, emojiCount.first));
        }

        if (!foundSelf && !selfEmoji.empty()) {
          LOG_DEBUG("insert missing reaction for self");
          emojiCountsSorted.insert(std::make_pair(1.1, selfEmoji));
        }

        bool firstReaction = true;
        for (auto emojiCount = emojiCountsSorted.rbegin();
             emojiCount != emojiCountsSorted.rend(); ++emojiCount) {
          reactionsText += (firstReaction ? " " : "  ");
          if (emojiCount->second == selfEmoji) {
            // Highlight own reaction emoji
            reactionsText += "" + emojiCount->second + "*";
          } else {
            reactionsText += emojiCount->second;
          }

          if (emojiCount->first > 1.5) {
            reactionsText += " " + FileUtil::GetSuffixedCount(
                                       static_cast<ssize_t>(emojiCount->first));
          }

          firstReaction = false;
        }

        if (!reactionsText.empty()) {
          if (!emojiEnabled) {
            reactionsText = StrUtil::Textize(reactionsText);
          }

          const int maxReactionsLen = maxContentWidth - 4;
          std::wstring reactions = StrUtil::ToWString(reactionsText);
          if (StrUtil::WStringWidth(reactions) > maxReactionsLen) {
            reactions =
                StrUtil::TrimPadWString(reactions, maxReactionsLen) + L"... ";
          } else {
            reactions += L" ";
          }

          wlines.insert(wlines.end(), reactions);
          hasReaction = true;
        }
      }
    }

    const int previewSpace = maxMessageLines - (int)wlines.size();
    const ImageData *image = nullptr;
    if (hasAttachment && (previewSpace >= 3))
      image = GetImage(fileInfo, maxContentWidth, previewSpace);

    if ((int)wlines.size() > maxMessageLines) {
      wlines.resize(maxMessageLines);
      static const std::wstring truncated = L"[...]";
      if (hasAttachment && (maxMessageLines == 1)) {
        const int filenameWidth =
            std::max(maxContentWidth - StrUtil::WStringWidth(truncated) - 1, 0);
        wlines.front() = StrUtil::TrimWString(wlines.front(), filenameWidth) +
                         L" " + truncated;
      } else if (maxMessageLines > 0) {
        wlines.back() = truncated;
      }
      hasReaction = false;
    }

    MessageLayout layout{&msg,
                         isSelectedMessage,
                         std::move(wlines),
                         hasReaction,
                         hasPhoto || image != nullptr,
                         image};
    // The topmost message doesn't need a separator above it. If the
    // selection would be hidden, drop whole newer messages until it fits.
    if ((usedRows + layout.Height() > m_PaddedH + 1) && (index > selectedIndex))
      break;
    while (usedRows + layout.Height() > m_PaddedH + 1) {
      usedRows -= messages.front().Height();
      messages.pop_front();
      ++viewportShift;
    }
    usedRows += layout.Height();
    messages.push_back(std::move(layout));
  }

  if (viewportShift > 0)
    history.ShiftViewportForSelection(viewportShift);
  m_HistoryShowCount = messages.size();

  int bottom = m_PaddedH - 1;
  for (const MessageLayout &layout : messages) {
    const ChatMessage &msg = *layout.message;
    const bool isSelectedMessage = layout.selected;
    const bool highlightPhotoText = isSelectedMessage && layout.hasPhoto;
    const bool highlightFullRow = isSelectedMessage && !layout.hasPhoto;
    const auto &wlines = layout.lines;
    bottom -= layout.Height();
    const int headerY = bottom + 2;
    int attributeText =
        isSelectedMessage ? attributeTextSelected : attributeTextNormal;
    int colorPairText = [&]() {
      if (isSelectedMessage && hasColorTextSelected)
        return colorPairTextSelected;

      if (msg.isOutgoing)
        return colorPairTextSent;

      if (msg.senderId == currentChat.second)
        return colorPairTextRecv;

      static bool isUserColor =
          UiColorConfig::IsUserColor("history_text_recv_group_color");
      if (!isUserColor) {
        static int colorPairGroup =
            UiColorConfig::GetColorPair("history_text_recv_group_color");
        return colorPairGroup;
      }

      return UiColorConfig::GetUserColorPair("history_text_recv_group_color",
                                             msg.senderId);
    }();

    int attributeName =
        isSelectedMessage ? attributeNameSelected : attributeNameNormal;
    int colorPairName = [&]() {
      // selected color takes precedence over sent/recv/usercolor for the
      // selected message
      static bool hasColorSelected =
          UiColorConfig::HasColor("history_name_color_selected");
      if (isSelectedMessage && hasColorSelected) {
        static int colorPairSelected =
            UiColorConfig::GetColorPair("history_name_color_selected");
        return colorPairSelected;
      }

      if (msg.isOutgoing)
        return colorPairNameSent;

      if (msg.senderId == currentChat.second)
        return colorPairNameRecv;

      static bool isUserColor =
          UiColorConfig::IsUserColor("history_name_recv_group_color");
      if (!isUserColor) {
        static int colorPairGroup =
            UiColorConfig::GetColorPair("history_name_recv_group_color");
        return colorPairGroup;
      }

      int colorPairGroup = UiColorConfig::GetUserColorPair(
          "history_name_recv_group_color", msg.senderId);
      return colorPairGroup;
    }();

    std::string name =
        m_Model->GetContactNameLocked(currentChat.first, msg.senderId);
    if (!emojiEnabled) {
      name = StrUtil::Textize(name);
    }

    std::wstring wsender = StrUtil::ToWString(name);
    std::wstring wtime;
    if (developerMode) {
      wtime = L" (" + StrUtil::ToWString(std::to_string(msg.timeSent)) + L")";
    } else {
      if (msg.timeSent != std::numeric_limits<int64_t>::max()) {
        wtime = L" (" +
                StrUtil::ToWString(TimeUtil::GetTimeString(
                    msg.timeSent, false /* p_IsExport */)) +
                L")";
      }
    }

    m_Model->MarkReadLocked(currentChat.first, currentChat.second, msg.id,
                            (!msg.isOutgoing && !msg.isRead));

    static const std::string readIndicator =
        " " + UiConfig::GetStr("read_indicator");
    static const std::string editedIndicator =
        " " + UiConfig::GetStr("edited_indicator");
    static const std::string pinnedIndicator =
        " " + UiConfig::GetStr("pinned_indicator");
    std::wstring wreceipt = StrUtil::ToWString(msg.isRead ? readIndicator : "");
    std::wstring wedited =
        StrUtil::ToWString(msg.isEdited ? editedIndicator : "");
    std::wstring wpinned =
        StrUtil::ToWString(msg.isPinned ? pinnedIndicator : "");
    std::wstring wheader = wsender + wtime + wreceipt + wedited + wpinned;

    if (developerMode) {
      wheader = wheader + L" msg " + StrUtil::ToWString(msg.id) + L" user " +
                StrUtil::ToWString(msg.senderId);
    }

    int messageWidth = layout.image ? layout.image->cols : 0;
    for (const auto &wline : wlines) {
      messageWidth =
          std::max(messageWidth,
                   std::min(StrUtil::WStringWidth(wline), maxContentWidth));
    }
    const int messageX = msg.isOutgoing ? (m_PaddedW - messageWidth) : 0;

    int y = headerY + 1;
    for (auto wline = wlines.begin(); wline != wlines.end(); ++wline) {
      bool isAttachment = (wline->rfind(attachmentIndicator, 0) == 0);
      bool isQuote = (wline->rfind(quoteIndicator, 0) == 0);
      bool isReaction = layout.hasReaction && (wline == wlines.end() - 1);
      const bool highlightLine =
          isSelectedMessage && (!layout.hasPhoto || (!isQuote && !isReaction));

      int lineAttribute = highlightLine ? attributeText : attributeTextNormal;
      int lineColorPair = colorPairText;
      if (isAttachment && !(highlightLine && hasColorTextSelected)) {
        lineColorPair = colorPairTextAttachment;
      } else if (isQuote && !(highlightLine && hasColorTextSelected)) {
        lineColorPair = colorPairTextQuoted;
      } else if (isReaction) {
        lineColorPair = colorPairTextReaction;
      }

      const int lineWidth = msg.isOutgoing ? messageWidth : m_PaddedW;
      const std::wstring wdisp =
          (highlightPhotoText || isReaction)
              ? StrUtil::TrimWString(*wline, lineWidth)
              : StrUtil::TrimPadWString(*wline, lineWidth);
      if (highlightFullRow) {
        mvwhline(m_PaddedWin, y, 0, ' ' | lineAttribute | lineColorPair,
                 m_PaddedW);
      }
      wattron(m_PaddedWin, lineAttribute | lineColorPair);
      if (lineWidth > 0)
        UiDrawUtil::AddWStr(m_PaddedWin, y, messageX, wdisp, lineWidth);
      wattroff(m_PaddedWin, lineAttribute | lineColorPair);
      ++y;

      if (layout.image && (wline == wlines.begin())) {
        const int paddedX = m_X + ((m_X == 0) ? 0 : 1);
        const int imageX = msg.isOutgoing ? m_PaddedW - layout.image->cols : 0;
        imagePlacements.push_back(
            {layout.image, m_Y + 1 + y, paddedX + imageX});
        y += layout.image->rows;
      }
    }

    wattron(m_PaddedWin, attributeName | colorPairName);
    const int headerWidth =
        (msg.isOutgoing || highlightPhotoText)
            ? std::min(StrUtil::WStringWidth(wheader), m_PaddedW)
            : m_PaddedW;
    const int headerX = msg.isOutgoing ? (m_PaddedW - headerWidth) : 0;
    std::wstring wdisp = StrUtil::TrimPadWString(wheader, headerWidth);
    if (highlightFullRow) {
      mvwhline(m_PaddedWin, headerY, 0, ' ' | attributeName | colorPairName,
               m_PaddedW);
    }
    if (headerWidth > 0)
      UiDrawUtil::AddWStr(m_PaddedWin, headerY, headerX, wdisp, headerWidth);

    wattroff(m_PaddedWin, attributeName | colorPairName);
  }

  // Chafa can write straight into terminal cells outside ncurses' screen
  // model. Repaint those cells when the history changes.
  if (m_PresentedImages) {
    redrawwin(m_PaddedWin);
    m_PresentedImages = false;
  }
  wnoutrefresh(m_PaddedWin);

  if (m_PresentedKittyImages || (getenv("KITTY_WINDOW_ID") != nullptr)) {
    printf("\033_Ga=d,d=A\033\\");
    m_PresentedKittyImages = false;
  }
  const bool dialogActive = m_Model->GetListDialogActiveLocked() ||
                            m_Model->GetFileListDialogActiveLocked() ||
                            m_Model->GetMessageDialogActiveLocked();

  if (p_PresentImages && !dialogActive && !imagePlacements.empty()) {
    // Raw image output must follow its backing cells. Restore the terminal
    // cursor afterward so that it stays in sync with curses.
    doupdate();
    printf("\0337");
    for (const auto &placement : imagePlacements) {
      const ImageData &image = *placement.image;
      printf("\033[%d;%dH", placement.y + 1, placement.x + 1);
      fwrite(image.output.data(), 1, image.output.size(), stdout);
      m_PresentedKittyImages |= image.usesKittyGraphics;
    }
    printf("\0338");
    m_PresentedImages = true;
  }
  fflush(stdout);
}

const UiHistoryView::ImageData *
UiHistoryView::GetImage(const FileInfo &p_FileInfo, int p_MaxWidth,
                        int p_AvailableRows) {
  static const bool hasChafa = SysUtil::RunCommand("command -v chafa");
  if (!hasChafa || !UiModel::IsAttachmentDownloaded(p_FileInfo))
    return nullptr;

  const int maxImageHeight =
      std::min({UiConfig::MaxAttachmentImageHeight,
                std::max(1, UiConfig::GetNum("attachment_image_max_height")),
                p_AvailableRows});
  const std::string size =
      std::to_string(p_MaxWidth) + "x" + std::to_string(maxImageHeight);
  const std::string cacheKey = p_FileInfo.filePath + "|" + size;
  const auto cached = m_ImageData.find(cacheKey);
  if (cached != m_ImageData.end())
    return &cached->second;

  if (FileUtil::GetMimeType(p_FileInfo.filePath).rfind("image/", 0) != 0)
    return nullptr;

  std::string output;
  const std::string cmd =
      "chafa --probe off --relative on --exact-size off --animate off "
      "--scale max --size " +
      size + " '" + StrUtil::EscapeSingleQuote(p_FileInfo.filePath) + "'";
  if (!SysUtil::RunCommand(cmd, &output) || output.empty())
    return nullptr;

  int cols = p_MaxWidth;
  int rows = maxImageHeight;
  const bool usesKittyGraphics = output.find("\033_Ga=T,") != std::string::npos;
  const auto readDimension = [&](const std::string &key, int fallback) {
    const size_t pos = output.find(key);
    if (pos == std::string::npos)
      return fallback;
    return std::atoi(output.c_str() + pos + key.size());
  };
  if (usesKittyGraphics) {
    cols = readDimension(",c=", cols);
    rows = readDimension(",r=", rows);
  } else if (output.find("\033]1337;File=") != std::string::npos) {
    cols = readDimension(";width=", cols);
    rows = readDimension(";height=", rows);
  } else if (output.find("\033D") != std::string::npos) {
    // Chafa's relative symbol output moves down once per row and back by
    // the image width. Sixel output is in pixels, so retain its cell budget.
    rows = 0;
    for (size_t pos = output.find("\033D"); pos != std::string::npos;
         pos = output.find("\033D", pos + 2))
      ++rows;
    static const std::regex columnMove("\033\\[([0-9]+)D");
    std::smatch match;
    if (std::regex_search(output, match, columnMove))
      cols = std::atoi(match[1].str().c_str());
  }
  if ((cols < 1) || (cols > p_MaxWidth) || (rows < 1) ||
      (rows > maxImageHeight))
    return nullptr;

  return &m_ImageData
              .emplace(cacheKey, ImageData{std::move(output), cols, rows,
                                           usesKittyGraphics})
              .first->second;
}

int UiHistoryView::GetHistoryShowCount() { return m_HistoryShowCount; }

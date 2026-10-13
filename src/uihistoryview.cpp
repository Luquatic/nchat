// uihistoryview.cpp
//
// Copyright (c) 2019-2025 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uihistoryview.h"

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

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
#include "uimediapolicy.h"
#include "uimodel.h"

extern char** environ;

namespace
{
  bool IsProcessRunning(int p_ProcessId)
  {
    if (p_ProcessId <= 0) return false;

    siginfo_t processInfo = { };
    return (waitid(P_PID, p_ProcessId, &processInfo, WEXITED | WNOHANG | WNOWAIT) == 0) &&
      (processInfo.si_pid == 0);
  }

  void StopVideoProcess(int p_ProcessId, const std::string& p_SocketPath)
  {
    if (p_ProcessId > 0)
    {
      // mpv's terminal backends delete every terminal image during normal shutdown.
      ::kill(p_ProcessId, SIGKILL);
      while ((waitpid(p_ProcessId, nullptr, 0) < 0) && (errno == EINTR))
      {
      }
    }
    if (!p_SocketPath.empty())
    {
      unlink(p_SocketPath.c_str());
    }
  }

  bool SuspendVideoProcess(int p_ProcessId)
  {
    if ((p_ProcessId <= 0) || (::kill(p_ProcessId, SIGSTOP) != 0)) return false;

    siginfo_t processInfo = { };
    int result = 0;
    do
    {
      result = waitid(P_PID, p_ProcessId, &processInfo, WSTOPPED | WEXITED | WNOWAIT);
    }
    while ((result < 0) && (errno == EINTR));
    return (result == 0) && (processInfo.si_code == CLD_STOPPED);
  }

  bool WaitForVideoReady(int p_ProcessId, const std::string& p_SocketPath)
  {
    static const std::string request =
      "{\"command\":[\"get_property\",\"vo-configured\"],\"request_id\":1}\n";
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (std::chrono::steady_clock::now() < deadline)
    {
      if (!IsProcessRunning(p_ProcessId)) return false;

      const int socketFd = socket(AF_UNIX, SOCK_STREAM, 0);
      if (socketFd >= 0)
      {
        struct sockaddr_un address = { };
        address.sun_family = AF_UNIX;
        if (p_SocketPath.size() < sizeof(address.sun_path))
        {
          std::memcpy(address.sun_path, p_SocketPath.c_str(), p_SocketPath.size() + 1);
          if (connect(socketFd, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) == 0)
          {
#if defined(SO_NOSIGPIPE)
            const int noSigPipe = 1;
            setsockopt(socketFd, SOL_SOCKET, SO_NOSIGPIPE, &noSigPipe, sizeof(noSigPipe));
#endif
#if defined(MSG_NOSIGNAL)
            const ssize_t written = send(socketFd, request.data(), request.size(), MSG_NOSIGNAL);
#else
            const ssize_t written = send(socketFd, request.data(), request.size(), 0);
#endif
            std::string response;
            while ((written == static_cast<ssize_t>(request.size())) &&
                   (std::chrono::steady_clock::now() < deadline))
            {
              struct pollfd pollFd = { socketFd, POLLIN, 0 };
              if (poll(&pollFd, 1, 20) <= 0) continue;

              char buffer[1024] = { };
              const ssize_t count = read(socketFd, buffer, sizeof(buffer));
              if (count <= 0) break;
              response.append(buffer, count);
              if (response.find("\"request_id\":1") != std::string::npos)
              {
                if (response.find("\"data\":true") != std::string::npos)
                {
                  close(socketFd);
                  return true;
                }
                if (response.find('\n') != std::string::npos) break;
              }
            }
            close(socketFd);
          }
          else
          {
            close(socketFd);
          }
        }
        else
        {
          close(socketFd);
          return false;
        }
      }
      usleep(10000);
    }
    return false;
  }

  int StartVideoProcess(const std::string& p_Path, const std::string& p_SocketPath,
                        int p_X, int p_Y, int p_Width, int p_Height)
  {
    const std::vector<std::string> arguments =
    {
      "mpv", "--no-config", "--really-quiet", "--no-audio", "--loop-file=inf", "--vo=kitty",
      "--input-terminal=no", "--input-default-bindings=no", "--input-vo-keyboard=no", "--osc=no",
      "--osd-level=0", "--vo-kitty-alt-screen=no", "--vo-kitty-config-clear=no",
      "--input-ipc-server=" + p_SocketPath, "--vo-kitty-left=" + std::to_string(p_X + 1),
      "--vo-kitty-top=" + std::to_string(p_Y + 1), "--vo-kitty-width=" + std::to_string(p_Width),
      "--vo-kitty-height=" + std::to_string(p_Height), "--", p_Path
    };
    std::vector<char*> argv;
    for (const auto& argument : arguments)
    {
      argv.push_back(const_cast<char*>(argument.c_str()));
    }
    argv.push_back(nullptr);

    posix_spawn_file_actions_t fileActions;
    if (posix_spawn_file_actions_init(&fileActions) != 0) return 0;
    posix_spawn_file_actions_addopen(&fileActions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fileActions, STDOUT_FILENO, "/dev/tty", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fileActions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);

    pid_t processId = 0;
    const int result = posix_spawnp(&processId, argv[0], &fileActions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fileActions);
    return (result == 0) ? processId : 0;
  }
}

UiHistoryView::UiHistoryView(const UiViewParams& p_Params)
  : UiViewBase(p_Params)
{
  if (m_Enabled)
  {
    int hpad = (m_X == 0) ? 0 : 1;
    int vpad = 1;
    int paddedY = m_Y + vpad;
    int paddedX = m_X + hpad;
    m_PaddedH = m_H - (vpad * 2);
    m_PaddedW = m_W - (hpad * 2);
    if ((m_PaddedH > 0) && (m_PaddedW > 0))
    {
      m_PaddedWin = newwin(m_PaddedH, m_PaddedW, paddedY, paddedX);
    }
    if (m_PaddedWin == nullptr)
    {
      delwin(m_Win);
      m_Win = nullptr;
      m_Enabled = false;
      return;
    }

    static int attributeTextNormal = UiColorConfig::GetAttribute("history_text_attr");
    static int colorPairTextRecv = UiColorConfig::GetColorPair("history_text_recv_color");
    werase(m_Win);
    wbkgd(m_Win, attributeTextNormal | colorPairTextRecv | ' ');
    wrefresh(m_Win);
  }
}

UiHistoryView::~UiHistoryView()
{
  for (const auto& videoProcess : m_VideoProcesses)
  {
    StopVideoProcess(videoProcess.second.processId, videoProcess.second.socketPath);
  }
  const std::string restoreCursor = m_MediaCursor.Restore();
  fwrite(restoreCursor.data(), 1, restoreCursor.size(), stdout);
  fflush(stdout);
  if (m_PaddedWin != nullptr)
  {
    delwin(m_PaddedWin);
    m_PaddedWin = nullptr;
  }
}

void UiHistoryView::Draw()
{
  if (!m_Enabled || !m_Dirty) return;
  m_Dirty = false;

  curs_set(0);

  static int colorPairTextSent = UiColorConfig::GetColorPair("history_text_sent_color");
  static int colorPairTextRecv = UiColorConfig::GetColorPair("history_text_recv_color");
  static int colorPairTextQuoted = UiColorConfig::GetColorPair("history_text_quoted_color");
  static int colorPairTextReaction = UiColorConfig::GetColorPair("history_text_reaction_color");
  static int colorPairTextAttachment = UiColorConfig::GetColorPair("history_text_attachment_color");
  static int attributeTextNormal = UiColorConfig::GetAttribute("history_text_attr");
  static int attributeTextSelected = UiColorConfig::GetAttribute("history_text_attr_selected");

  static int colorPairNameSent = UiColorConfig::GetColorPair("history_name_sent_color");
  static int colorPairNameRecv = UiColorConfig::GetColorPair("history_name_recv_color");
  static int attributeNameNormal = UiColorConfig::GetAttribute("history_name_attr");
  static int attributeNameSelected = UiColorConfig::GetAttribute("history_name_attr_selected");

  static std::wstring attachmentIndicator =
    StrUtil::ToWString(UiConfig::GetStr("attachment_indicator") + " ");
  static std::wstring quoteIndicator = L"> ";

  std::pair<std::string, std::string>& currentChat = m_Model->GetCurrentChatLocked();
  const bool emojiEnabled = m_Model->GetEmojiEnabledLocked();
  static const bool developerMode = AppUtil::GetDeveloperMode();

  std::vector<std::string>& messageVec =
    m_Model->GetMessageVecLocked(currentChat.first, currentChat.second);
  std::unordered_map<std::string, ChatMessage>& messages =
    m_Model->GetMessagesLocked(currentChat.first, currentChat.second);
  const int messageOffset = std::max(m_Model->GetMessageOffsetLocked(currentChat.first, currentChat.second), 0);
  const int messageSelectionOffset =
    std::max(m_Model->GetMessageSelectionOffsetLocked(currentChat.first, currentChat.second), 0);
  const int firstMessageOffset = std::min(messageOffset, (int)messageVec.size());

  werase(m_PaddedWin);
  wbkgd(m_PaddedWin, attributeTextNormal | colorPairTextRecv | ' ');

  m_HistoryShowCount = 0;

  struct winsize terminalSize = { };
  ioctl(STDOUT_FILENO, TIOCGWINSZ, &terminalSize);
  const int cellWidth = ((COLS > 0) && (terminalSize.ws_xpixel > 0))
    ? terminalSize.ws_xpixel / COLS : 10;
  const int cellHeight = ((LINES > 0) && (terminalSize.ws_ypixel > 0))
    ? terminalSize.ws_ypixel / LINES : 20;

  struct ImagePlacement
  {
    std::string cacheKey;
    int y;
    int x;
    bool isOutgoing;
  };
  std::vector<ImagePlacement> imagePlacements;

  bool firstMessage = true;
  int y = m_PaddedH - 1;
  int currentMessageOffset = firstMessageOffset;
  for (auto it = std::next(messageVec.begin(), firstMessageOffset); it != messageVec.end();
       ++it, ++currentMessageOffset)
  {
    bool isSelectedMessage = m_Model->GetSelectMessageActiveLocked() &&
      (currentMessageOffset == messageSelectionOffset);

    auto msgIt = messages.find(*it);
    if (msgIt == messages.end())
    {
      LOG_WARNING("message %s missing", it->c_str());
      continue;
    }

    ChatMessage& msg = msgIt->second;
    const int maxContentWidth = std::max((m_PaddedW * 7) / 10, 1);

    int attributeText = isSelectedMessage ? attributeTextSelected : attributeTextNormal;
    int colorPairText = [&]()
    {
      if (msg.isOutgoing) return colorPairTextSent;

      if (msg.senderId == currentChat.second) return colorPairTextRecv;

      static bool isUserColor = UiColorConfig::IsUserColor("history_text_recv_group_color");
      if (!isUserColor)
      {
        static int colorPairGroup = UiColorConfig::GetColorPair("history_text_recv_group_color");
        return colorPairGroup;
      }

      int colorPairGroup = UiColorConfig::GetUserColorPair("history_text_recv_group_color",
                                                           msg.senderId);
      return colorPairGroup;
    }();

    std::vector<std::wstring> wlines;
    if (!msg.text.empty())
    {
      std::string text = msg.text;
      StrUtil::SanitizeMessageStr(text);
      if (!emojiEnabled)
      {
        text = StrUtil::Textize(text);
      }

      wlines = StrUtil::WordWrap(StrUtil::ToWString(text), maxContentWidth, false, false, false, 2);
    }

    // Quoted message
    if (!msg.quotedId.empty())
    {
      std::string quotedText;
      auto quotedIt = messages.find(msg.quotedId);
      if (quotedIt != messages.end())
      {
        if (!quotedIt->second.text.empty())
        {
          quotedText = StrUtil::Split(quotedIt->second.text, '\n').at(0);
          if (!emojiEnabled)
          {
            quotedText = StrUtil::Textize(quotedText);
          }
        }
        else if (!quotedIt->second.fileInfo.empty())
        {
          FileInfo fileInfo = ProtocolUtil::FileInfoFromHex(quotedIt->second.fileInfo);
          quotedText = FileUtil::BaseName(fileInfo.filePath);
        }
      }
      else
      {
        m_Model->FetchCachedMessageLocked(currentChat.first, currentChat.second, msg.quotedId);
        quotedText = "";
      }

      int maxQuoteLen = maxContentWidth - 3;
      std::wstring quote = quoteIndicator + StrUtil::ToWString(quotedText);
      if (StrUtil::WStringWidth(quote) > maxQuoteLen)
      {
        quote = StrUtil::TrimPadWString(quote, maxQuoteLen) + L"...";
      }

      wlines.insert(wlines.begin(), quote);
    }

    // File attachment
    if (!msg.fileInfo.empty())
    {
      FileInfo fileInfo = ProtocolUtil::FileInfoFromHex(msg.fileInfo);
      static const std::set<std::string> imageExtensions =
      {
        ".avif", ".bmp", ".gif", ".heic", ".heif", ".jpeg", ".jpg", ".png", ".tif", ".tiff", ".webp"
      };
      const std::string fileExtension = StrUtil::ToLower(FileUtil::GetFileExt(fileInfo.filePath));
      const bool isImage = (fileInfo.fileType.rfind("image/", 0) == 0) || imageExtensions.count(fileExtension);
      const bool isVideoPreview = (fileInfo.fileType == "video/x-f4v") || (fileExtension == ".f4v");

      // special case handling selection-triggered download, and handling cache's old setting
      static const bool isAttachmentPrefetchAll =
        (AppConfig::GetNum("attachment_prefetch") == AttachmentPrefetchAll);
      static const bool isAttachmentPrefetchSelected =
        (AppConfig::GetNum("attachment_prefetch") == AttachmentPrefetchSelected);
      if (isImage || isVideoPreview || isAttachmentPrefetchAll ||
          (isSelectedMessage && isAttachmentPrefetchSelected))
      {
        if (!UiModel::IsAttachmentDownloaded(fileInfo) && UiModel::IsAttachmentDownloadable(fileInfo))
        {
          m_Model->DownloadAttachmentLocked(currentChat.first, currentChat.second, *it,
                                            fileInfo.fileId, DownloadFileActionNone);
          fileInfo = ProtocolUtil::FileInfoFromHex(msg.fileInfo);
        }
      }

      std::string fileName = FileUtil::BaseName(fileInfo.filePath);
      std::string fileStatus;
      if (fileInfo.fileStatus == FileStatusNone)
      {
        // should not happen
        static const std::string statusNone = " -";
        fileStatus = statusNone;
      }
      else if (fileInfo.fileStatus == FileStatusNotDownloaded)
      {
        static const std::string statusNotDownloaded = " " + UiConfig::GetStr("downloadable_indicator");
        fileStatus = statusNotDownloaded;
      }
      else if (fileInfo.fileStatus == FileStatusDownloaded)
      {
        static const std::string statusDownloaded = "";
        fileStatus = statusDownloaded;
      }
      else if (fileInfo.fileStatus == FileStatusDownloading)
      {
        static const std::string statusDownloading = " " + UiConfig::GetStr("syncing_indicator");
        fileStatus = statusDownloading;
      }
      else if (fileInfo.fileStatus == FileStatusDownloadFailed)
      {
        static const std::string statusDownloadFailed = " " + UiConfig::GetStr("failed_indicator");
        fileStatus = statusDownloadFailed;
      }

      std::wstring fileStr = attachmentIndicator + StrUtil::ToWString(fileName + fileStatus);
      wlines.insert(wlines.begin(), fileStr);

      static const bool hasChafa = SysUtil::RunCommand("command -v chafa");
      if (hasChafa && UiModel::IsAttachmentDownloaded(fileInfo))
      {
        static const bool hasMpv = SysUtil::RunCommand("command -v mpv");
        const int maxImageHeight = std::min(std::max(1, UiConfig::GetNum("attachment_image_max_height")),
                                            std::max(1, m_PaddedH / 2));
        const bool hasKitty = getenv("KITTY_WINDOW_ID") != nullptr;
        if (UiMediaPolicy::ShouldAutoplayVideo(isVideoPreview, isSelectedMessage, hasMpv, hasKitty))
        {
          const std::string cacheKey = "video|" + fileInfo.filePath + "|" +
            std::to_string(maxContentWidth) + "x" + std::to_string(maxImageHeight);
          auto videoIt = m_VideoData.find(cacheKey);
          if (videoIt == m_VideoData.end())
          {
            int pixelWidth = maxContentWidth * std::max(cellWidth, 1);
            int pixelHeight = maxImageHeight * std::max(cellHeight, 1);
            static const bool hasFfprobe = SysUtil::RunCommand("command -v ffprobe");
            std::string dimensions;
            const std::string cmd = "ffprobe -v error -select_streams v:0 "
              "-show_entries stream=width,height -of csv=s=x:p=0 '" +
              StrUtil::EscapeSingleQuote(fileInfo.filePath) + "'";
            if (hasFfprobe && SysUtil::RunCommand(cmd, &dimensions))
            {
              const size_t separator = dimensions.find('x');
              const int sourceWidth = std::atoi(dimensions.c_str());
              const int sourceHeight = (separator == std::string::npos) ? 0 :
                std::atoi(dimensions.c_str() + separator + 1);
              if ((sourceWidth > 0) && (sourceHeight > 0))
              {
                if ((int64_t)sourceWidth * pixelHeight <= (int64_t)pixelWidth * sourceHeight)
                {
                  pixelWidth = std::max(1, sourceWidth * pixelHeight / sourceHeight);
                }
                else
                {
                  pixelHeight = std::max(1, sourceHeight * pixelWidth / sourceWidth);
                }
              }
            }

            const int videoCols = std::max(1, (pixelWidth + std::max(cellWidth, 1) - 1) /
              std::max(cellWidth, 1));
            const int videoRows = std::max(1, (pixelHeight + std::max(cellHeight, 1) - 1) /
              std::max(cellHeight, 1));
            videoIt = m_VideoData.emplace(cacheKey, VideoData
              { fileInfo.filePath, videoCols, videoRows, pixelWidth, pixelHeight }).first;
          }
          wlines.insert(std::next(wlines.begin()), videoIt->second.rows - 1, L"");
          wlines.insert(std::next(wlines.begin()), L"\x01" + StrUtil::ToWString(cacheKey));
        }
        else
        {
          std::string previewPath = fileInfo.filePath;
          if (isVideoPreview)
          {
            static const bool hasFfmpeg = SysUtil::RunCommand("command -v ffmpeg");
            previewPath = FileUtil::GetTempDir() + "/video-preview-" +
              UiMediaPolicy::GetVideoPreviewCacheVersion() + "-" +
              std::to_string(std::hash<std::string>{ }(fileInfo.filePath)) + ".png";
            if (hasFfmpeg && !FileUtil::Exists(previewPath))
            {
              const std::string tempPreviewPath = previewPath + ".tmp.png";
              unlink(tempPreviewPath.c_str());
              const std::string inputArg = "ffmpeg -loglevel error -y -i '" +
                StrUtil::EscapeSingleQuote(fileInfo.filePath) + "' ";
              const std::string outputArg = "-frames:v 1 '" +
                StrUtil::EscapeSingleQuote(tempPreviewPath) + "'";
              const std::string iconCmd = inputArg + "-vf \"" +
                UiMediaPolicy::GetVideoPreviewFilter() + "\" " + outputArg;
              bool generated = SysUtil::RunCommand(iconCmd) &&
                (FileUtil::GetMimeType(tempPreviewPath).rfind("image/", 0) == 0);
              if (!generated)
              {
                unlink(tempPreviewPath.c_str());
                generated = SysUtil::RunCommand(inputArg + outputArg) &&
                  (FileUtil::GetMimeType(tempPreviewPath).rfind("image/", 0) == 0);
              }
              if (generated)
              {
                FileUtil::Move(tempPreviewPath, previewPath);
              }
              else
              {
                unlink(tempPreviewPath.c_str());
              }
            }
          }

          if (FileUtil::GetMimeType(previewPath).rfind("image/", 0) == 0)
          {
            const std::string cacheKey = previewPath + "|" + std::to_string(maxContentWidth) + "x" +
              std::to_string(maxImageHeight);
            auto imageIt = m_ImageData.find(cacheKey);
            if (imageIt == m_ImageData.end())
            {
              std::string output;
              const std::string cmd =
                "chafa --probe off --relative on --exact-size off --animate off --scale max --size " +
                std::to_string(maxContentWidth) + "x" + std::to_string(maxImageHeight) + " '" +
                StrUtil::EscapeSingleQuote(previewPath) + "'";
              if (SysUtil::RunCommand(cmd, &output))
              {
                const size_t colsPos = output.find(",c=");
                const size_t rowsPos = output.find(",r=");
                const int imageCols = std::max(1, (colsPos == std::string::npos) ? maxContentWidth :
                  std::atoi(output.c_str() + colsPos + 3));
                const int imageRows = std::max(1, (rowsPos == std::string::npos) ? maxImageHeight :
                  std::atoi(output.c_str() + rowsPos + 3));
                imageIt = m_ImageData.emplace(cacheKey, ImageData
                  { std::move(output), imageCols, imageRows }).first;
              }
            }

            if (imageIt != m_ImageData.end())
            {
              wlines.insert(std::next(wlines.begin()), imageIt->second.rows - 1, L"");
              wlines.insert(std::next(wlines.begin()), L"\x01" + StrUtil::ToWString(cacheKey));
            }
          }
        }
      }
    }

    // Reactions
    int reactionLines = 0;
    static bool reactionsEnabled = UiConfig::GetBool("reactions_enabled");
    if (reactionsEnabled)
    {
      std::string selfEmoji;
      auto sit = msg.reactions.senderEmojis.find(s_ReactionsSelfId);
      if (sit != msg.reactions.senderEmojis.end())
      {
        selfEmoji = sit->second;
      }

      // Allow also if we have self emoji, even if not yet consolidated into count
      if (!msg.reactions.emojiCounts.empty() || !selfEmoji.empty())
      {
        bool foundSelf = false;
        std::string reactionsText;
        std::multimap<float, std::string> emojiCountsSorted;
        for (const auto& emojiCount : msg.reactions.emojiCounts)
        {
          float count = emojiCount.second;
          if (emojiCount.first == selfEmoji)
          {
            count += 0.1; // for equal count, prioritize own selected reaction
            foundSelf = true;
          }

          emojiCountsSorted.insert(std::make_pair(count, emojiCount.first));
        }

        if (!foundSelf && !selfEmoji.empty())
        {
          LOG_DEBUG("insert missing reaction for self");
          emojiCountsSorted.insert(std::make_pair(1.1, selfEmoji));
        }

        bool firstReaction = true;
        for (auto emojiCount = emojiCountsSorted.rbegin(); emojiCount != emojiCountsSorted.rend(); ++emojiCount)
        {
          reactionsText += (firstReaction ? " " : "  ");
          if (emojiCount->second == selfEmoji)
          {
            // Highlight own reaction emoji
            reactionsText += "" + emojiCount->second + "*";
          }
          else
          {
            reactionsText += emojiCount->second;
          }

          if (emojiCount->first > 1.5)
          {
            reactionsText += " " + FileUtil::GetSuffixedCount(static_cast<ssize_t>(emojiCount->first));
          }

          firstReaction = false;
        }

        if (!reactionsText.empty())
        {
          if (!emojiEnabled)
          {
            reactionsText = StrUtil::Textize(reactionsText);
          }

          const int maxReactionsLen = maxContentWidth - 4;
          std::wstring reactions = StrUtil::ToWString(reactionsText);
          if (StrUtil::WStringWidth(reactions) > maxReactionsLen)
          {
            reactions = StrUtil::TrimPadWString(reactions, maxReactionsLen) + L"... ";
          }
          else
          {
            reactions += L" ";
          }

          wlines.insert(wlines.end(), reactions);
          reactionLines = 1;
        }
      }
    }

    const int maxMessageLines = (m_PaddedH - 1);
    if (firstMessage && ((int)wlines.size() > maxMessageLines))
    {
      wlines.resize(maxMessageLines - 1);
      wlines.push_back(L"[...]");
      reactionLines = 0;
    }

    int attributeName = isSelectedMessage ? attributeNameSelected : attributeNameNormal;
    int colorPairName = [&]()
    {
      if (msg.isOutgoing) return colorPairNameSent;

      if (msg.senderId == currentChat.second) return colorPairNameRecv;

      static bool isUserColor = UiColorConfig::IsUserColor("history_name_recv_group_color");
      if (!isUserColor)
      {
        static int colorPairGroup = UiColorConfig::GetColorPair("history_name_recv_group_color");
        return colorPairGroup;
      }

      int colorPairGroup = UiColorConfig::GetUserColorPair("history_name_recv_group_color",
                                                           msg.senderId);
      return colorPairGroup;
    }();

    std::string name = m_Model->GetContactNameLocked(currentChat.first, msg.senderId);
    if (!emojiEnabled)
    {
      name = StrUtil::Textize(name);
    }

    std::wstring wsender = StrUtil::ToWString(name);
    std::wstring wtime;
    if (developerMode)
    {
      wtime = L" (" + StrUtil::ToWString(std::to_string(msg.timeSent)) + L")";
    }
    else
    {
      if (msg.timeSent != std::numeric_limits<int64_t>::max())
      {
        wtime = L" (" + StrUtil::ToWString(TimeUtil::GetTimeString(msg.timeSent, false /* p_IsExport */)) + L")";
      }
    }

    m_Model->MarkReadLocked(currentChat.first, currentChat.second, *it, (!msg.isOutgoing && !msg.isRead));

    static const std::string readIndicator = " " + UiConfig::GetStr("read_indicator");
    static const std::string editedIndicator = " " + UiConfig::GetStr("edited_indicator");
    static const std::string pinnedIndicator = " " + UiConfig::GetStr("pinned_indicator");
    std::wstring wreceipt = StrUtil::ToWString(msg.isRead ? readIndicator : "");
    std::wstring wedited = StrUtil::ToWString(msg.isEdited ? editedIndicator : "");
    std::wstring wpinned = StrUtil::ToWString(msg.isPinned ? pinnedIndicator : "");
    std::wstring wheader = wsender + wtime + wreceipt + wedited + wpinned;

    if (developerMode)
    {
      wheader = wheader +
        L" msg " + StrUtil::ToWString(msg.id) +
        L" user " + StrUtil::ToWString(msg.senderId);
    }

    int messageWidth = 0;
    for (const auto& wline : wlines)
    {
      if (wline.rfind(L"\x01", 0) == 0)
      {
        const std::string cacheKey = StrUtil::ToString(wline.substr(1));
        auto imageIt = m_ImageData.find(cacheKey);
        auto videoIt = m_VideoData.find(cacheKey);
        if (imageIt != m_ImageData.end()) messageWidth = std::max(messageWidth, imageIt->second.cols);
        if (videoIt != m_VideoData.end()) messageWidth = std::max(messageWidth, videoIt->second.cols);
        continue;
      }
      messageWidth = std::max(messageWidth, std::min(StrUtil::WStringWidth(wline), maxContentWidth));
    }
    const int messageX = msg.isOutgoing ? (m_PaddedW - messageWidth) : 0;

    for (auto wline = wlines.rbegin(); wline != wlines.rend(); ++wline)
    {
      bool isAttachment = (wline->rfind(attachmentIndicator, 0) == 0);
      bool isImage = (wline->rfind(L"\x01", 0) == 0);
      bool isQuote = (wline->rfind(quoteIndicator, 0) == 0);
      bool isReaction = (reactionLines == 1) && (std::distance(wline, wlines.rbegin()) == 0);

      int lineAttribute = attributeText;
      int lineColorPair = colorPairText;
      if (isAttachment)
      {
        lineColorPair = colorPairTextAttachment;
      }
      else if (isQuote)
      {
        lineColorPair = colorPairTextQuoted;
      }
      else if (isReaction)
      {
        lineAttribute = isSelectedMessage ? attributeTextSelected : attributeTextNormal;
        lineColorPair = colorPairTextReaction;
      }

      if (isSelectedMessage)
      {
        mvwhline(m_PaddedWin, y, 0, ' ' | lineAttribute | lineColorPair, m_PaddedW);
      }

      if (isImage)
      {
        const int paddedX = m_X + ((m_X == 0) ? 0 : 1);
        imagePlacements.push_back(
          { StrUtil::ToString(wline->substr(1)), m_Y + 1 + y, paddedX + messageX, msg.isOutgoing });
      }
      else
      {
        wattron(m_PaddedWin, lineAttribute | lineColorPair);
      }

      const int lineWidth = msg.isOutgoing ? messageWidth : m_PaddedW;
      if (!isImage)
      {
        const std::wstring wdisp = isReaction ? *wline : StrUtil::TrimPadWString(*wline, lineWidth);
        mvwaddnwstr(m_PaddedWin, y, messageX, wdisp.c_str(), std::min((int)wdisp.size(), lineWidth));
      }

      if (!isImage)
      {
        wattroff(m_PaddedWin, lineAttribute | lineColorPair);
      }

      if (--y < 0) break;
    }

    if (y < 0) break;

    wattron(m_PaddedWin, attributeName | colorPairName);
    const int headerWidth = msg.isOutgoing ? std::min(StrUtil::WStringWidth(wheader), m_PaddedW) : m_PaddedW;
    const int headerX = msg.isOutgoing ? (m_PaddedW - headerWidth) : 0;
    std::wstring wdisp = StrUtil::TrimPadWString(wheader, headerWidth);
    if (isSelectedMessage)
    {
      mvwhline(m_PaddedWin, y, 0, ' ' | attributeName | colorPairName, m_PaddedW);
    }
    mvwaddnwstr(m_PaddedWin, y, headerX, wdisp.c_str(), std::min((int)wdisp.size(), headerWidth));

    wattroff(m_PaddedWin, attributeName | colorPairName);

    ++m_HistoryShowCount;

    if (--y < 0) break;

    if (--y < 0) break;

    firstMessage = false;
  }

  wrefresh(m_PaddedWin);

  if (getenv("KITTY_WINDOW_ID") != nullptr)
  {
    printf("\033_Ga=d,d=A\033\\");
  }
  const bool dialogActive = m_Model->GetListDialogActiveLocked() ||
    m_Model->GetFileListDialogActiveLocked() || m_Model->GetMessageDialogActiveLocked();

  std::unordered_map<std::string, VideoProcess> desiredVideoProcesses;
  if (!dialogActive)
  {
    for (const auto& placement : imagePlacements)
    {
      auto videoIt = m_VideoData.find(placement.cacheKey);
      const int paddedRight = m_X + m_W - ((m_X == 0) ? 0 : 1);
      if (videoIt != m_VideoData.end())
      {
        const VideoData& video = videoIt->second;
        const int mediaX = placement.isOutgoing ? paddedRight - video.cols : placement.x;
        const std::string processKey = placement.cacheKey + "|" + std::to_string(mediaX) + "x" +
          std::to_string(placement.y);
        desiredVideoProcesses[processKey] = VideoProcess
          { 0, placement.cacheKey, mediaX, placement.y, video.pixelWidth, video.pixelHeight, "", false };
      }
    }
  }

  for (const auto& videoProcess : m_VideoProcesses)
  {
    auto desiredIt = desiredVideoProcesses.find(videoProcess.first);
    const VideoProcess& current = videoProcess.second;
    if ((desiredIt != desiredVideoProcesses.end()) && IsProcessRunning(current.processId) &&
        (desiredIt->second.x == current.x) && (desiredIt->second.y == current.y) &&
        (desiredIt->second.pixelWidth == current.pixelWidth) &&
        (desiredIt->second.pixelHeight == current.pixelHeight))
    {
      desiredIt->second.processId = current.processId;
      desiredIt->second.socketPath = current.socketPath;
      desiredIt->second.suspended = current.suspended;
    }
    else
    {
      StopVideoProcess(current.processId, current.socketPath);
    }
  }
  m_VideoProcesses = std::move(desiredVideoProcesses);

  if (!dialogActive)
  {
    for (auto& videoProcess : m_VideoProcesses)
    {
      VideoProcess& process = videoProcess.second;
      if (process.processId != 0) continue;

      const VideoData& video = m_VideoData.at(process.cacheKey);
      process.socketPath = FileUtil::GetTempDir() + "/nchat-mpv-" + std::to_string(getpid()) + "-" +
        std::to_string(std::hash<std::string>{ }(videoProcess.first)) + ".sock";
      unlink(process.socketPath.c_str());

      process.processId = StartVideoProcess(video.path, process.socketPath, process.x, process.y,
                                            process.pixelWidth, process.pixelHeight);
      if (process.processId > 0)
      {
        const bool isReady = WaitForVideoReady(process.processId, process.socketPath);
        printf("\033[?1003l");
        if (isReady && SuspendVideoProcess(process.processId))
        {
          process.suspended = true;
        }
        else
        {
          StopVideoProcess(process.processId, process.socketPath);
          process.processId = 0;
          process.socketPath.clear();
        }
      }
    }

    for (const auto& placement : imagePlacements)
    {
      auto imageIt = m_ImageData.find(placement.cacheKey);
      if (imageIt == m_ImageData.end()) continue;

      const int paddedRight = m_X + m_W - ((m_X == 0) ? 0 : 1);
      const ImageData& image = imageIt->second;
      const int mediaX = placement.isOutgoing ? paddedRight - image.cols : placement.x;
      printf("\033[%d;%dH", placement.y + 1, mediaX + 1);
      fwrite(image.output.data(), 1, image.output.size(), stdout);
    }
  }
  fflush(stdout);

  for (auto videoProcess = m_VideoProcesses.begin(); videoProcess != m_VideoProcesses.end();)
  {
    videoProcess = (videoProcess->second.processId > 0) ? std::next(videoProcess) :
      m_VideoProcesses.erase(videoProcess);
  }
}

void UiHistoryView::SuspendMedia()
{
  for (auto videoProcess = m_VideoProcesses.begin(); videoProcess != m_VideoProcesses.end();)
  {
    VideoProcess& process = videoProcess->second;
    if (process.suspended || SuspendVideoProcess(process.processId))
    {
      process.suspended = true;
      ++videoProcess;
    }
    else
    {
      StopVideoProcess(process.processId, process.socketPath);
      videoProcess = m_VideoProcesses.erase(videoProcess);
    }
  }
  const std::string restoreCursor = m_MediaCursor.Restore();
  fwrite(restoreCursor.data(), 1, restoreCursor.size(), stdout);
  fflush(stdout);
}

void UiHistoryView::ResumeMedia()
{
  const std::string saveCursor = m_MediaCursor.Save(!m_VideoProcesses.empty());
  fwrite(saveCursor.data(), 1, saveCursor.size(), stdout);
  fflush(stdout);
  for (auto videoProcess = m_VideoProcesses.begin(); videoProcess != m_VideoProcesses.end();)
  {
    VideoProcess& process = videoProcess->second;
    if (process.suspended && (::kill(process.processId, SIGCONT) == 0))
    {
      process.suspended = false;
      ++videoProcess;
    }
    else if (process.suspended)
    {
      StopVideoProcess(process.processId, process.socketPath);
      videoProcess = m_VideoProcesses.erase(videoProcess);
    }
    else
    {
      ++videoProcess;
    }
  }
  if (m_VideoProcesses.empty())
  {
    const std::string restoreCursor = m_MediaCursor.Restore();
    fwrite(restoreCursor.data(), 1, restoreCursor.size(), stdout);
    fflush(stdout);
  }
}

bool UiHistoryView::HasActiveMedia() const
{
  return !m_VideoProcesses.empty();
}

int UiHistoryView::GetHistoryShowCount()
{
  return m_HistoryShowCount;
}

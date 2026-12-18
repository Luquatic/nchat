// uiterminalpaste.h
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <locale>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

class UiTerminalPaste {
public:
  struct Paste {
    std::string mime;
    std::string data;
    std::string error;
    uint64_t context = 0;
  };

  void BeginPacket() {
    m_Packet.clear();
    m_InPacket = true;
    m_Escape = false;
    m_Discard = false;
    m_Expired = false;
    m_Resync.clear();
    m_LastInput = std::chrono::steady_clock::now();
  }

  void SetContext(uint64_t p_Context) {
    if (m_Context == p_Context)
      return;
    m_Context = p_Context;
    m_Transfers.clear();
    m_Requests.clear();
    m_Pastes.clear();
    if (m_InPacket)
      m_Discard = true;
  }

  void CancelPacket() {
    m_InPacket = false;
    m_Packet.clear();
    m_Transfers.clear();
    m_Requests.clear();
    m_Pastes.clear();
  }

  void Expire(std::chrono::steady_clock::time_point p_Now) {
    if (m_InPacket && !m_Expired &&
        (p_Now - m_LastInput > std::chrono::seconds(30))) {
      m_Discard = true;
      m_Expired = true;
      m_Transfers.clear();
      m_Requests.clear();
      m_Pastes.push_back(
          {"", "",
           "Clipboard transfer interrupted. Retry paste or press Ctrl+Q.",
           m_Context});
    }
    for (auto it = m_Transfers.begin(); it != m_Transfers.end();) {
      if (p_Now - it->second.updated > std::chrono::seconds(30)) {
        it = m_Transfers.erase(it);
        m_Pastes.push_back(
            {"", "", "Terminal clipboard read timed out.", m_Context});
      } else
        ++it;
    }
  }

  // OSC 5522's prefix is recognized by ncurses. The remaining packet is ASCII,
  // including base64-encoded binary data, and may arrive over several reads.
  void Feed(char p_Char) {
    if (!m_InPacket)
      return;
    m_LastInput = std::chrono::steady_clock::now();
    if ((p_Char == '\007') || (m_Escape && (p_Char == '\\'))) {
      m_InPacket = false;
      if (!m_Discard)
        ProcessPacket();
      m_Packet.clear();
      return;
    }

    // A new OSC prefix also recovers a truncated packet. It cannot occur in
    // base64 payloads, so leftover clipboard bytes never become editor
    // commands.
    if (p_Char == '\033') {
      m_Resync = "\033";
      m_ReportResync = !m_Discard;
    } else if (!m_Resync.empty())
      m_Resync += p_Char;
    const std::string prefix = "\033]5522;";
    if (m_Resync == prefix) {
      m_Transfers.clear();
      m_Requests.clear();
      if (m_ReportResync) {
        m_Pastes.push_back(
            {"", "", "Incomplete terminal clipboard packet.", m_Context});
      }
      BeginPacket();
      return;
    }
    if (prefix.compare(0, m_Resync.size(), m_Resync) != 0)
      m_Resync.clear();

    if (m_Escape)
      m_Discard = true;
    m_Escape = (p_Char == '\033');
    if (!m_Escape && !m_Discard) {
      if (m_Packet.size() >= 16384)
        m_Discard = true;
      else
        m_Packet += p_Char;
    }
  }

  bool InPacket() const { return m_InPacket; }
  bool HasPaste() const { return !m_Pastes.empty(); }

  Paste TakePaste() {
    if (m_Pastes.empty())
      return {};
    Paste paste = std::move(m_Pastes.front());
    m_Pastes.pop_front();
    return paste;
  }

  std::string TakeRequest() {
    if (m_Requests.empty())
      return {};
    std::string request = std::move(m_Requests.front());
    m_Requests.pop_front();
    return request;
  }

  static std::string ImageExtension(const std::string &p_Mime) {
    for (const auto &type : SupportedTypes()) {
      if (type.first == p_Mime)
        return type.second;
    }
    return "";
  }

private:
  static const std::vector<std::pair<std::string, std::string>> &
  SupportedTypes() {
    // Preference order, followed by the extension used for image attachments.
    static const std::vector<std::pair<std::string, std::string>> types = {
        {"image/png", ".png"},
        {"image/jpeg", ".jpg"},
        {"image/webp", ".webp"},
        {"image/gif", ".gif"},
        {"text/plain;charset=utf-8", ""},
        {"text/plain", ""},
        {"UTF8_STRING", ""},
    };
    return types;
  }

  struct Transfer {
    Paste paste;
    std::string password;
    std::string location;
    bool started = false;
    std::chrono::steady_clock::time_point updated =
        std::chrono::steady_clock::now();
  };

  static const std::string &Alphabet() {
    static const std::string alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    return alphabet;
  }

  static std::string Encode(const std::string &p_Data) {
    std::string encoded;
    unsigned value = 0;
    int bits = -6;
    for (unsigned char ch : p_Data) {
      value = (value << 8) | ch;
      bits += 8;
      while (bits >= 0) {
        encoded += Alphabet()[(value >> bits) & 63];
        bits -= 6;
      }
    }
    if (bits > -6)
      encoded += Alphabet()[(value << -bits) & 63];
    while (encoded.size() % 4)
      encoded += '=';
    return encoded;
  }

  static bool Decode(const std::string &p_Data, std::string &p_Output) {
    if (p_Data.size() % 4)
      return false;
    unsigned value = 0;
    int bits = -8;
    size_t padding = 0;
    for (char ch : p_Data) {
      if (ch == '=') {
        if (++padding > 2)
          return false;
        continue;
      }
      const size_t index = Alphabet().find(ch);
      if (padding || (index == std::string::npos))
        return false;
      value = (value << 6) | static_cast<unsigned>(index);
      bits += 6;
      if (bits >= 0) {
        p_Output += static_cast<char>((value >> bits) & 255);
        bits -= 8;
      }
    }
    return ((padding == 0 && bits == -8) ||
            (padding == 1 && bits == -6 && (value & 3) == 0) ||
            (padding == 2 && bits == -4 && (value & 15) == 0));
  }

  void ProcessPacket() {
    const size_t separator = m_Packet.find(';');
    std::map<std::string, std::string> fields;
    std::istringstream metadata(m_Packet.substr(0, separator));
    std::string field;
    while (std::getline(metadata, field, ':')) {
      const size_t equal = field.find('=');
      if (equal != std::string::npos)
        fields[field.substr(0, equal)] = field.substr(equal + 1);
    }
    if (fields["type"] != "read")
      return;

    const std::string id = fields["id"];
    const std::string status = fields["status"];
    if (status == "OK") {
      if (id.empty())
        m_Transfers[id] = Transfer();
      auto it = m_Transfers.find(id);
      if (it == m_Transfers.end())
        return;
      Transfer &transfer = it->second;
      transfer.started = true;
      transfer.paste.context = m_Context;
      transfer.updated = std::chrono::steady_clock::now();
      transfer.paste.data.clear();
      transfer.password = fields["pw"];
      transfer.location = fields["loc"];
      return;
    }

    auto it = m_Transfers.find(id);
    if (it == m_Transfers.end())
      return;
    Transfer &transfer = it->second;
    transfer.updated = std::chrono::steady_clock::now();
    if (status == "DATA" && transfer.started && transfer.paste.error.empty()) {
      std::string mime;
      std::string data;
      if ((separator == std::string::npos) || !Decode(fields["mime"], mime) ||
          !Decode(m_Packet.substr(separator + 1), data) ||
          (id.empty() ? (mime != ".") : (mime != transfer.paste.mime))) {
        transfer.paste.error = "Invalid terminal clipboard data.";
      } else if (transfer.paste.data.size() + data.size() >
                 (id.empty() ? 65536u : 64u * 1024 * 1024)) {
        transfer.paste.error = "Pasted content exceeds the 64 MiB limit.";
      } else {
        transfer.paste.mime = mime;
        transfer.paste.data += data;
      }
    } else if (status == "DONE") {
      Transfer finished = std::move(transfer);
      m_Transfers.erase(it);
      if (id.empty() && finished.paste.error.empty())
        RequestData(finished);
      else if (!id.empty()) {
        if (!finished.paste.error.empty())
          finished.paste.data.clear();
        m_Pastes.push_back(std::move(finished.paste));
      }
    } else if (status != "DATA") {
      m_Transfers.erase(it);
      m_Pastes.push_back({"", "",
                          "Terminal clipboard read failed (" + status + ").",
                          m_Context});
    }
  }

  void RequestData(const Transfer &p_Offer) {
    std::istringstream types(p_Offer.paste.data);
    types.imbue(std::locale::classic());
    std::map<std::string, bool> available;
    std::string mime;
    while (types >> mime)
      available[mime] = true;

    for (const auto &type : SupportedTypes()) {
      if (available.count(type.first)) {
        mime = type.first;
        break;
      }
      mime.clear();
    }
    if (mime.empty() || m_Transfers.size() >= 8)
      return;

    std::string decodedPassword;
    if (!Decode(p_Offer.password, decodedPassword))
      return;
    if (!p_Offer.location.empty() && p_Offer.location != "primary")
      return;

    const std::string id = "nchat" + std::to_string(++m_Index);
    Transfer transfer;
    transfer.paste.mime = mime;
    transfer.paste.context = p_Offer.paste.context;
    m_Transfers[id] = std::move(transfer);
    std::string request = "\033]5522;type=read:id=" + id;
    if (p_Offer.location == "primary")
      request += ":loc=primary";
    if (!p_Offer.password.empty())
      request += ":pw=" + p_Offer.password + ":name=UGFzdGUgZXZlbnQ=";
    m_Requests.push_back(request + ";" + Encode(mime) + "\033\\");
  }

  bool m_InPacket = false;
  bool m_Escape = false;
  bool m_Discard = false;
  bool m_Expired = false;
  bool m_ReportResync = false;
  std::string m_Packet;
  std::string m_Resync;
  uint64_t m_Context = 0;
  std::chrono::steady_clock::time_point m_LastInput;
  unsigned m_Index = 0;
  std::map<std::string, Transfer> m_Transfers;
  std::deque<std::string> m_Requests;
  std::deque<Paste> m_Pastes;
};

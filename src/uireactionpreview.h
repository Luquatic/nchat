// uireactionpreview.h - Notification text for a reaction to an outgoing message
#pragma once

#include "protocol.h"

inline std::string UiReactionPreview(const ChatMessage &p_Target,
                                     const std::string &p_Emoji) {
  if (!p_Target.isOutgoing || p_Target.isDeleted || p_Emoji.empty())
    return "";
  if (p_Target.text.empty())
    return "Reacted " + p_Emoji + " to your message";
  return "Reacted " + p_Emoji + " to \"" + p_Target.text + "\"";
}

// test011.cpp - Desktop notification previews for reactions
#include "uireactionpreview.h"
#include "unittest.h"

int main() {
  ChatMessage target;
  target.isOutgoing = true;
  target.text = "I'll bring \"coffee\"";
  unittest::ExpectEqual(std::string, UiReactionPreview(target, "👍🏽"),
                        "Reacted 👍🏽 to \"I'll bring \"coffee\"\"");
  unittest::ExpectTrue(UiReactionPreview(target, "").empty());
  target.isOutgoing = false;
  unittest::ExpectTrue(UiReactionPreview(target, "👍🏽").empty());
  target.isOutgoing = true;
  target.isDeleted = true;
  unittest::ExpectTrue(UiReactionPreview(target, "👍🏽").empty());
  target.isDeleted = false;
  target.text.clear();
  unittest::ExpectEqual(std::string, UiReactionPreview(target, "❤️"),
                        "Reacted ❤️ to your message");
}

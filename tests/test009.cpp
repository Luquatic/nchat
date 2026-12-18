// test009.cpp - Terminal clipboard paste events
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include <chrono>
#include <iostream>
#include <string>

#include "uiterminalpaste.h"
#include "unittest.h"

static void Packet(UiTerminalPaste &p_Paste, const std::string &p_Packet,
                   bool p_Bell = false) {
  p_Paste.BeginPacket();
  for (char ch : p_Packet + (p_Bell ? "\007" : "\033\\"))
    p_Paste.Feed(ch);
}

static void OfferImage(UiTerminalPaste &p_Paste) {
  Packet(p_Paste, "type=read:status=OK:pw=c2VjcmV0");
  // Leading/trailing whitespace, with text offered before the image.
  Packet(p_Paste,
         "type=read:status=DATA:mime=Lg==;IHRleHQvcGxhaW4gaW1hZ2UvcG5nCg==");
  Packet(p_Paste, "type=read:status=DONE");
}

static void TestImagePreferredAndTokenUsed() {
  UiTerminalPaste paste;
  OfferImage(paste);
  unittest::ExpectEqual(std::string, paste.TakeRequest(),
                        "\033]5522;type=read:id=nchat1:pw=c2VjcmV0:name="
                        "UGFzdGUgZXZlbnQ=;aW1hZ2UvcG5n\033\\");
  unittest::ExpectFalse(paste.HasPaste());

  Packet(paste, "type=read:status=OK:id=nchat1");
  Packet(paste, "type=read:status=DATA:id=nchat1:mime=aW1hZ2UvcG5n;iVBORw==");
  Packet(paste, "type=read:status=DATA:id=nchat1:mime=aW1hZ2UvcG5n;DQoaCgA=");
  unittest::ExpectFalse(paste.HasPaste());
  Packet(paste, "type=read:status=DONE:id=nchat1");
  unittest::ExpectTrue(paste.HasPaste());
  const auto result = paste.TakePaste();
  unittest::ExpectEqual(std::string, result.mime, "image/png");
  unittest::ExpectEqual(std::string, result.data,
                        std::string("\x89PNG\r\n\x1a\n\0", 9));
  unittest::ExpectEqual(std::string, result.error, "");
  unittest::ExpectFalse(paste.HasPaste());
}

static void TestPrimarySelectionAndUnicodeText() {
  UiTerminalPaste paste;
  Packet(paste, "type=read:status=OK:loc=primary", true);
  Packet(paste,
         "type=read:status=DATA:mime=Lg==;dGV4dC9wbGFpbjtjaGFyc2V0PXV0Zi04",
         true);
  Packet(paste, "type=read:status=DONE", true);
  unittest::ExpectEqual(std::string, paste.TakeRequest(),
                        "\033]5522;type=read:id=nchat1:loc=primary;"
                        "dGV4dC9wbGFpbjtjaGFyc2V0PXV0Zi04\033\\");
  Packet(paste, "type=read:status=OK:id=nchat1");
  Packet(paste, "type=read:status=DATA:id=nchat1:mime="
                "dGV4dC9wbGFpbjtjaGFyc2V0PXV0Zi04;Y2Fmw6kK");
  Packet(paste, "type=read:status=DONE:id=nchat1");
  unittest::ExpectEqual(std::string, paste.TakePaste().data, "café\n");
}

static void TestMalformedDataNeverBecomesAPaste() {
  UiTerminalPaste paste;
  OfferImage(paste);
  paste.TakeRequest();
  Packet(paste, "type=read:status=OK:id=nchat1");
  Packet(paste,
         "type=read:status=DATA:id=nchat1:mime=aW1hZ2UvcG5n;not base64!");
  Packet(paste, "type=read:status=DONE:id=nchat1");
  unittest::ExpectTrue(paste.HasPaste());
  const auto result = paste.TakePaste();
  unittest::ExpectTrue(!result.error.empty());
  unittest::ExpectTrue(result.data.empty());
}

static void TestDeniedReadAndNextPasteRecovery() {
  UiTerminalPaste paste;
  OfferImage(paste);
  paste.TakeRequest();
  Packet(paste, "type=read:status=EPERM:id=nchat1");
  unittest::ExpectTrue(!paste.TakePaste().error.empty());
  OfferImage(paste);
  unittest::ExpectTrue(paste.TakeRequest().find("id=nchat2") !=
                       std::string::npos);
}

static void TestUnrequestedDataIsIgnored() {
  UiTerminalPaste paste;
  Packet(paste, "type=read:status=OK:id=unknown");
  Packet(paste, "type=read:status=DATA:id=unknown:mime=aW1hZ2UvcG5n;aGVsbG8=");
  Packet(paste, "type=read:status=DONE:id=unknown");
  unittest::ExpectFalse(paste.HasPaste());
}

static void TestFragmentedAndOversizedPackets() {
  UiTerminalPaste paste;
  paste.BeginPacket();
  for (char ch : std::string("type=read:status=OK\033"))
    paste.Feed(ch);
  unittest::ExpectTrue(paste.InPacket());
  paste.Feed('\\');
  unittest::ExpectFalse(paste.InPacket());

  Packet(paste, std::string(20000, 'x'));
  unittest::ExpectFalse(paste.InPacket());
  unittest::ExpectFalse(paste.HasPaste());
  OfferImage(paste);
  unittest::ExpectTrue(!paste.TakeRequest().empty());
}

static void TestOverlappingPastesStaySeparate() {
  UiTerminalPaste paste;
  OfferImage(paste);
  paste.TakeRequest();
  OfferImage(paste);
  paste.TakeRequest();
  Packet(paste, "type=read:status=OK:id=nchat2");
  Packet(paste, "type=read:status=DATA:id=nchat2:mime=aW1hZ2UvcG5n;dHdv");
  Packet(paste, "type=read:status=DONE:id=nchat2");
  Packet(paste, "type=read:status=OK:id=nchat1");
  Packet(paste, "type=read:status=DATA:id=nchat1:mime=aW1hZ2UvcG5n;b25l");
  Packet(paste, "type=read:status=DONE:id=nchat1");
  unittest::ExpectEqual(std::string, paste.TakePaste().data, "two");
  unittest::ExpectEqual(std::string, paste.TakePaste().data, "one");
}

static void TestContextChangesCancelPendingPastes() {
  UiTerminalPaste paste;
  paste.SetContext(1);
  OfferImage(paste);
  paste.TakeRequest();
  paste.SetContext(2); // Switched chat or opened/closed a dialog.
  Packet(paste, "type=read:status=OK:id=nchat1");
  Packet(paste, "type=read:status=DATA:id=nchat1:mime=aW1hZ2UvcG5n;b25l");
  Packet(paste, "type=read:status=DONE:id=nchat1");
  unittest::ExpectFalse(paste.HasPaste());

  OfferImage(paste);
  paste.TakeRequest();
  Packet(paste, "type=read:status=OK:id=nchat2");
  Packet(paste, "type=read:status=DATA:id=nchat2:mime=aW1hZ2UvcG5n;dHdv");
  Packet(paste, "type=read:status=DONE:id=nchat2");
  unittest::ExpectEqual(uint64_t, paste.TakePaste().context, 2);
}

static void TestInterruptedPacketsQuarantineDataAndResynchronize() {
  UiTerminalPaste paste;
  paste.BeginPacket();
  for (char ch : std::string("type=read:status=DATA"))
    paste.Feed(ch);
  paste.Expire(std::chrono::steady_clock::now() + std::chrono::seconds(31));
  unittest::ExpectTrue(!paste.TakePaste().error.empty());
  unittest::ExpectTrue(
      paste.InPacket()); // Never interpret leftover bytes as commands.
  for (char ch : std::string("leftover\033]5522;type=read:status=OK\033\\"))
    paste.Feed(ch);
  unittest::ExpectFalse(paste.InPacket());
  Packet(paste, "type=read:status=DATA:mime=Lg==;aW1hZ2UvcG5n");
  Packet(paste, "type=read:status=DONE");
  unittest::ExpectTrue(!paste.TakeRequest().empty());
}

static void TestResynchronizationDoesNotDeliverPartialContent() {
  UiTerminalPaste paste;
  OfferImage(paste);
  paste.TakeRequest();
  Packet(paste, "type=read:status=OK:id=nchat1");
  Packet(paste, "type=read:status=DATA:id=nchat1:mime=aW1hZ2UvcG5n;b25l");
  paste.BeginPacket();
  for (char ch :
       std::string("type=read:status=DATA:id=nchat1:mime=aW1hZ2UvcG5n;dHdv"))
    paste.Feed(ch);
  for (char ch : std::string("\033]5522;type=read:status=DONE:id=nchat1\033\\"))
    paste.Feed(ch);
  const auto result = paste.TakePaste();
  unittest::ExpectTrue(!result.error.empty());
  unittest::ExpectTrue(result.data.empty());
  unittest::ExpectFalse(paste.HasPaste());
}

int main() {
  try {
    TestImagePreferredAndTokenUsed();
    TestPrimarySelectionAndUnicodeText();
    TestMalformedDataNeverBecomesAPaste();
    TestDeniedReadAndNextPasteRecovery();
    TestUnrequestedDataIsIgnored();
    TestFragmentedAndOversizedPackets();
    TestOverlappingPastesStaySeparate();
    TestContextChangesCancelPendingPastes();
    TestInterruptedPacketsQuarantineDataAndResynchronize();
    TestResynchronizationDoesNotDeliverPartialContent();
  } catch (const std::exception &ex) {
    std::cout << "exception: " << ex.what() << std::endl;
    return 1;
  }
  std::cout << "Terminal paste tests passed\n";
  return 0;
}

package main

import (
	"context"
	"reflect"
	"testing"
	"time"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/proto/waSyncAction"
	"go.mau.fi/whatsmeow/proto/waWeb"
	"go.mau.fi/whatsmeow/store/sqlstore"
	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/types/events"
)

func TestMediaNotificationBody(t *testing.T) {
	caption, gifMIME, playback := "Caption stays in chat", "image/gif", true
	for _, tc := range []struct {
		msg  *waE2E.Message
		want string
	}{
		{&waE2E.Message{ImageMessage: &waE2E.ImageMessage{Caption: &caption}}, "📷 Sent a photo"},
		{&waE2E.Message{VideoMessage: &waE2E.VideoMessage{Caption: &caption}}, "📹 Sent a video"},
		{&waE2E.Message{PtvMessage: &waE2E.VideoMessage{}}, "📹 Sent a video"},
		{&waE2E.Message{VideoMessage: &waE2E.VideoMessage{GifPlayback: &playback}}, "🎞️ Sent a GIF"},
		{&waE2E.Message{ImageMessage: &waE2E.ImageMessage{Mimetype: &gifMIME}}, "🎞️ Sent a GIF"},
		{&waE2E.Message{Conversation: &caption}, ""},
	} {
		if got := mediaNotificationBody(tc.msg); got != tc.want {
			t.Errorf("got %q, want %q", got, tc.want)
		}
	}
}

func TestVoiceMessageNotificationBody(t *testing.T) {
	voiceNote := true
	duration, short, zero := uint32(84), uint32(5), uint32(0)
	for _, tc := range []struct {
		audio *waE2E.AudioMessage
		want  string
	}{
		{&waE2E.AudioMessage{PTT: &voiceNote, Seconds: &duration}, "🎤 Voice message (1:24)"},
		{&waE2E.AudioMessage{PTT: &voiceNote, Seconds: &short}, "🎤 Voice message (0:05)"},
		{&waE2E.AudioMessage{PTT: &voiceNote}, "🎤 Voice message"},
		{&waE2E.AudioMessage{PTT: &voiceNote, Seconds: &zero}, "🎤 Voice message"},
		{&waE2E.AudioMessage{Seconds: &duration}, ""},
	} {
		if got := mediaNotificationBody(&waE2E.Message{AudioMessage: tc.audio}); got != tc.want {
			t.Errorf("got %q, want %q", got, tc.want)
		}
	}
}

func TestIncomingEventTime(t *testing.T) {
	const millis = 1700000000123
	live := events.Message{Info: types.MessageInfo{Timestamp: time.UnixMilli(millis)}}
	if got := incomingEventTime(&live); got != millis {
		t.Fatalf("live timestamp = %d, want %d", got, millis)
	}

	for name, modify := range map[string]func(*events.Message){
		"self":          func(e *events.Message) { e.Info.IsFromMe = true },
		"history":       func(e *events.Message) { e.SourceWebMsg = &waWeb.WebMessageInfo{} },
		"unavailable":   func(e *events.Message) { e.UnavailableRequestID = "request" },
		"retry":         func(e *events.Message) { e.RetryCount = 1 },
		"unwrappedEdit": func(e *events.Message) { e.IsEdit = true },
		"messageEdit":   func(e *events.Message) { e.Info.Edit = types.EditAttributeMessageEdit },
		"missingTime":   func(e *events.Message) { e.Info.Timestamp = time.Time{} },
	} {
		t.Run(name, func(t *testing.T) {
			event := live
			modify(&event)
			if got := incomingEventTime(&event); got != 0 {
				t.Fatalf("timestamp = %d, want 0", got)
			}
		})
	}
}

func TestInboundMuteBeforeChatIsKnown(t *testing.T) {
	ctx := context.Background()
	container, err := sqlstore.New(ctx, "sqlite3", "file::memory:?_foreign_keys=on", nil)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = container.Close() })

	pn := types.NewJID("123", types.DefaultUserServer)
	lid := types.NewJID("456", types.HiddenUserServer)
	group := types.NewJID("789", types.GroupServer)
	if err := container.LIDMap.PutLIDMapping(ctx, lid, pn); err != nil {
		t.Fatal(err)
	}

	handler := WmEventHandler{connId: 17}
	device := container.NewDevice()
	device.LIDs = container.LIDMap
	clients[handler.connId] = whatsmeow.NewClient(device, nil)
	t.Cleanup(func() { delete(clients, handler.connId) })

	type update struct {
		connId    int
		chatId    string
		alternate string
		muteUntil int64
	}
	var got []update
	notify := func(connId int, chatId string, alternate string, muteUntil int64) {
		got = append(got, update{connId, chatId, alternate, muteUntil})
	}

	timed := int64(1893456000123)
	indefinite := int64(-1)
	muted, unmuted := true, false
	for _, event := range []*events.Mute{
		{JID: lid, Action: &waSyncAction.MuteAction{Muted: &muted, MuteEndTimestamp: &timed}},
		{JID: group, Action: &waSyncAction.MuteAction{Muted: &muted, MuteEndTimestamp: &indefinite}},
		{JID: pn, Action: &waSyncAction.MuteAction{Muted: &unmuted, MuteEndTimestamp: &timed}},
	} {
		handler.HandleMute(event, notify)
	}

	want := []update{
		{17, "123@s.whatsapp.net", "456@lid", 1893456000123},
		{17, "789@g.us", "", -1},
		{17, "123@s.whatsapp.net", "456@lid", 0},
	}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("mute updates = %#v, want %#v", got, want)
	}
}

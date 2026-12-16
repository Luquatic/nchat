package main

import (
	"testing"
	"time"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/proto/waWeb"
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

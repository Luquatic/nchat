package main

import (
	"testing"
	"time"

	"go.mau.fi/whatsmeow/proto/waWeb"
	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/types/events"
)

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

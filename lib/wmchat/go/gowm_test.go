package main

import (
	"context"
	"errors"
	"reflect"
	"testing"
	"time"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/appstate"
	"go.mau.fi/whatsmeow/proto/waAdv"
	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/proto/waSyncAction"
	"go.mau.fi/whatsmeow/proto/waWeb"
	"go.mau.fi/whatsmeow/store"
	"go.mau.fi/whatsmeow/store/sqlstore"
	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/types/events"
)

func TestChangeChatMuteUsesSyncedAccountState(t *testing.T) {
	ctx := context.Background()
	container, err := sqlstore.New(ctx, "sqlite3", "file::memory:?_foreign_keys=on", nil)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = container.Close() })
	device := container.NewDevice()
	deviceID := types.NewJID("555", types.DefaultUserServer)
	device.ID = &deviceID
	device.Account = &waAdv.ADVSignedDeviceIdentity{
		Details: []byte{0}, AccountSignature: make([]byte, 64),
		AccountSignatureKey: make([]byte, 32), DeviceSignature: make([]byte, 64),
	}
	if err := device.Save(ctx); err != nil {
		t.Fatal(err)
	}
	client := whatsmeow.NewClient(device, nil)
	handler := WmEventHandler{connId: 17}
	handler.mutesReadySince.Store(time.Now().UnixMilli())
	pn := types.NewJID("123", types.DefaultUserServer)
	lid := types.NewJID("456", types.HiddenUserServer)
	if err := container.LIDMap.PutLIDMapping(ctx, lid, pn); err != nil {
		t.Fatal(err)
	}

	var published []int64
	notify := func(connID int, chat, alias string, until int64) {
		if connID != 17 || chat != pn.String() || alias != lid.String() {
			t.Fatalf("wrong mute target: %d %q %q", connID, chat, alias)
		}
		published = append(published, until)
	}
	rejected := errors.New("patch rejected")
	send := func(_ context.Context, patch appstate.PatchInfo) error {
		if len(published) != 0 {
			t.Fatal("mute published before sync")
		}
		if patch.Type != appstate.WAPatchRegularHigh || len(patch.Mutations) != 1 ||
			!reflect.DeepEqual(patch.Mutations[0].Index, []string{"mute", lid.String()}) {
			t.Fatalf("wrong account-state patch: %#v", patch)
		}
		return rejected
	}
	if err := handler.changeChatMute(ctx, client, pn.String(), 8*60*60, send, notify); !errors.Is(err, rejected) {
		t.Fatalf("send error = %v, want %v", err, rejected)
	}
	if len(published) != 0 {
		t.Fatal("rejected send published a mute")
	}
	if err := handler.changeChatMute(ctx, client, pn.String(), 8*60*60,
		func(context.Context, appstate.PatchInfo) error { return nil }, notify); err == nil {
		t.Fatal("an acknowledged send without synced state was treated as confirmed")
	}
	if len(published) != 0 {
		t.Fatal("unconfirmed send published a mute")
	}

	var deadline int64
	sync := func(ctx context.Context, patch appstate.PatchInfo) error {
		action := patch.Mutations[0].Value.GetMuteAction()
		if action.GetMuted() {
			deadline = action.GetMuteEndTimestamp()
			if deadline-patch.Timestamp.UnixMilli() != 28_800_000 {
				t.Fatalf("unexpected 8-hour deadline: %d", deadline)
			}
			return device.ChatSettings.PutMutedUntil(ctx, lid, time.UnixMilli(deadline), patch.Timestamp)
		}
		if action.MuteEndTimestamp != nil {
			t.Fatal("unmute patch carried a mute deadline")
		}
		return device.ChatSettings.PutMutedUntil(ctx, lid, time.Time{}, patch.Timestamp)
	}
	if err := handler.changeChatMute(ctx, client, pn.String(), 8*60*60, sync, notify); err != nil {
		t.Fatal(err)
	}
	if err := handler.changeChatMute(ctx, client, pn.String(), -1,
		func(context.Context, appstate.PatchInfo) error {
			t.Fatal("active mute was replaced without an unmute")
			return nil
		}, notify); err == nil {
		t.Fatal("active mute can only be unmuted")
	}
	if err := handler.changeChatMute(ctx, client, pn.String(), 0, sync, notify); err != nil {
		t.Fatal(err)
	}
	if want := []int64{deadline, 0}; !reflect.DeepEqual(published, want) {
		t.Fatalf("published mute updates = %v, want %v", published, want)
	}

	group := types.NewJID("789", types.GroupServer)
	if err := handler.changeChatMute(ctx, client, group.String(), -1,
		func(ctx context.Context, patch appstate.PatchInfo) error {
			mutation := patch.Mutations[0]
			action := mutation.Value.GetMuteAction()
			if !reflect.DeepEqual(mutation.Index, []string{"mute", group.String()}) ||
				!action.GetMuted() || action.GetMuteEndTimestamp() != -1 {
				t.Fatalf("wrong indefinite group mute: %v %v", mutation.Index, action)
			}
			return device.ChatSettings.PutMutedUntil(ctx, group, store.MutedForever, patch.Timestamp)
		}, func(connID int, chat, alias string, until int64) {
			if connID != 17 || chat != group.String() || alias != "" || until != -1 {
				t.Fatalf("wrong confirmed group mute: %d %q %q %d", connID, chat, alias, until)
			}
			published = append(published, until)
		}); err != nil {
		t.Fatal(err)
	}
	if want := []int64{deadline, 0, -1}; !reflect.DeepEqual(published, want) {
		t.Fatalf("published mute updates = %v, want %v", published, want)
	}
}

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

func TestReconcileMuteAfterRestartAndReconnect(t *testing.T) {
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
	device := container.NewDevice()
	deviceID := types.NewJID("555", types.DefaultUserServer)
	device.ID = &deviceID
	device.Account = &waAdv.ADVSignedDeviceIdentity{
		Details:             []byte{0},
		AccountSignature:    make([]byte, 64),
		AccountSignatureKey: make([]byte, 32),
		DeviceSignature:     make([]byte, 64),
	}
	if err := device.Save(ctx); err != nil {
		t.Fatal(err)
	}
	client := whatsmeow.NewClient(device, nil)
	connID := AddConn(client, t.TempDir(), 0)
	t.Cleanup(func() { RemoveConn(connID) })
	handler := GetHandler(connID)

	type update struct {
		chat, alias string
		until       int64
	}
	var got map[string]update
	notify := func(_ int, chat, alias string, until int64) {
		got[chat] = update{chat, alias, until}
	}
	put := func(chat types.JID, until time.Time, updatedAt int64) {
		t.Helper()
		if err := device.ChatSettings.PutMutedUntil(ctx, chat, until, time.UnixMilli(updatedAt)); err != nil {
			t.Fatal(err)
		}
	}
	reconcile := func(want map[string]update) {
		t.Helper()
		got = make(map[string]update)
		if handler.canNotifyForChat(pn.String(), 0) || handler.canNotifyForChat(group.String(), 0) {
			t.Fatal("notification eligible before mute reconciliation")
		}
		if err := handler.finishMuteSync(ctx, client, notify); err != nil {
			t.Fatal(err)
		}
		readySince := handler.mutesReadySince.Load()
		if !handler.canNotifyForChat(pn.String(), readySince) || !handler.canNotifyForChat(group.String(), readySince) {
			t.Fatal("notifications still gated after mute reconciliation")
		}
		if handler.canNotifyForChat(group.String(), readySince-1000) {
			t.Fatal("offline backlog replayed after mute reconciliation")
		}
		if !reflect.DeepEqual(got, want) {
			t.Fatalf("reconciled mute updates = %#v, want %#v", got, want)
		}
	}
	deadline := int64(1700000000123)
	put(lid, time.UnixMilli(deadline), deadline-3000)
	put(group, store.MutedForever, deadline-3000)
	reconcile(map[string]update{
		pn.String():    {pn.String(), lid.String(), deadline},
		group.String(): {group.String(), "", -1},
	})

	// The phone changed the setting under the other alias while disconnected.
	handler.stopMuteSync()
	put(pn, time.Time{}, deadline+1000)
	put(lid, time.UnixMilli(deadline), deadline-1000)
	reconcile(map[string]update{
		pn.String():    {pn.String(), lid.String(), 0},
		group.String(): {group.String(), "", -1},
	})

	unmuted := false
	changedAt := time.UnixMilli(deadline + 2000)
	put(group, time.Time{}, changedAt.UnixMilli())
	handler.HandleMute(&events.Mute{
		JID: group, Timestamp: changedAt, Action: &waSyncAction.MuteAction{Muted: &unmuted},
	}, notify)
	if goMute := got[group.String()]; goMute.until != 0 {
		t.Fatalf("live unmute after reconnect published %#v", goMute)
	}
}

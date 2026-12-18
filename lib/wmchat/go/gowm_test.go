package main

import (
	"context"
	"errors"
	"fmt"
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
	device := newMuteTestDevice(t, ctx, container)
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
	for i, change := range []struct {
		event *events.Mute
		until time.Time
	}{
		{&events.Mute{JID: lid, Action: &waSyncAction.MuteAction{Muted: &muted, MuteEndTimestamp: &timed}}, time.UnixMilli(timed)},
		{&events.Mute{JID: group, Action: &waSyncAction.MuteAction{Muted: &muted, MuteEndTimestamp: &indefinite}}, store.MutedForever},
		{&events.Mute{JID: pn, Action: &waSyncAction.MuteAction{Muted: &unmuted, MuteEndTimestamp: &timed}}, time.Time{}},
	} {
		change.event.Timestamp = time.UnixMilli(int64(i + 1000))
		if err := device.ChatSettings.PutMutedUntil(ctx, change.event.JID, change.until, change.event.Timestamp); err != nil {
			t.Fatal(err)
		}
		handler.HandleMute(change.event, notify)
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

func TestMuteEventWithoutReadableStoreDoesNotConfirmState(t *testing.T) {
	handler := WmEventHandler{connId: 18}
	device := &store.Device{LIDs: &store.NoopStore{}}
	clients[handler.connId] = whatsmeow.NewClient(device, nil)
	t.Cleanup(func() { delete(clients, handler.connId) })
	muted, indefinite := true, int64(-1)
	handler.HandleMute(&events.Mute{
		JID:    types.NewJID("789", types.GroupServer),
		Action: &waSyncAction.MuteAction{Muted: &muted, MuteEndTimestamp: &indefinite},
	}, func(int, string, string, int64) {
		t.Error("unreadable store must not confirm the event payload")
	})
}

type unreadableLIDStore struct {
	store.LIDStore
}

func (unreadableLIDStore) GetLIDForPN(context.Context, types.JID) (types.JID, error) {
	return types.EmptyJID, errors.New("cannot read alias")
}

func newMuteTestDevice(t *testing.T, ctx context.Context, container *sqlstore.Container) *store.Device {
	t.Helper()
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
	return device
}

type muteRecoveryTransport struct {
	fetch func(context.Context, appstate.WAPatchName, bool, bool) error
	send  func(context.Context, *waE2E.Message) (whatsmeow.SendResponse, error)
}

func (transport muteRecoveryTransport) FetchAppState(ctx context.Context, name appstate.WAPatchName, fullSync, onlyIfNotSynced bool) error {
	return transport.fetch(ctx, name, fullSync, onlyIfNotSynced)
}

func (transport muteRecoveryTransport) SendPeerMessage(ctx context.Context, msg *waE2E.Message) (whatsmeow.SendResponse, error) {
	return transport.send(ctx, msg)
}

func TestMuteSyncRecoversFailedSnapshotFromPhone(t *testing.T) {
	ctx, cancel := context.WithTimeout(context.Background(), 2*time.Second)
	defer cancel()
	container, err := sqlstore.New(ctx, "sqlite3", "file::memory:?_foreign_keys=on", nil)
	if err != nil {
		t.Fatal(err)
	}
	defer container.Close()
	device := newMuteTestDevice(t, ctx, container)
	client := whatsmeow.NewClient(device, nil)
	connID := AddConn(client, t.TempDir(), 0)
	defer RemoveConn(connID)
	handler := GetHandler(connID)
	group := types.NewJID("789", types.GroupServer)
	AddKnownChat(connID, group.String())
	recovered := make(chan struct{}, 1)
	handler.muteRecoveryComplete = recovered

	var published []int64
	notify := func(_ int, chat, alias string, until int64) {
		if chat != group.String() || alias != "" {
			t.Fatalf("unexpected mute target: %q, alias %q", chat, alias)
		}
		published = append(published, until)
	}
	applyUnmute := func(ctx context.Context, patch appstate.PatchInfo) error {
		if patch.Mutations[0].Value.GetMuteAction().GetMuted() {
			t.Fatal("expected an unmute write")
		}
		return device.ChatSettings.PutMutedUntil(ctx, group, time.Time{}, patch.Timestamp)
	}
	fetches, requests := 0, 0
	transport := muteRecoveryTransport{
		fetch: func(_ context.Context, name appstate.WAPatchName, fullSync, onlyIfNotSynced bool) error {
			fetches++
			if fetches != 1 || name != appstate.WAPatchRegularHigh || !fullSync || onlyIfNotSynced {
				t.Fatal("expected one full mute snapshot fetch before phone recovery")
			}
			return fmt.Errorf("failed to verify snapshot: %w", appstate.ErrMismatchingLTHash)
		},
		send: func(_ context.Context, msg *waE2E.Message) (whatsmeow.SendResponse, error) {
			requests++
			request := msg.GetProtocolMessage().GetPeerDataOperationRequestMessage()
			if request.GetPeerDataOperationRequestType() != waE2E.PeerDataOperationRequestType_COMPANION_SYNCD_SNAPSHOT_FATAL_RECOVERY ||
				request.GetSyncdCollectionFatalRecoveryRequest().GetCollectionName() != string(appstate.WAPatchRegularHigh) {
				t.Fatal("expected a recovery snapshot request for the mute collection")
			}
			handler.HandleEvent(&events.AppStateSyncComplete{Name: appstate.WAPatchRegularHigh})
			if len(recovered) != 0 {
				t.Fatal("ordinary completion mistaken for a phone recovery")
			}
			if err := handler.changeChatMute(ctx, client, group.String(), alwaysChoice,
				func(context.Context, appstate.PatchInfo) error {
					t.Fatal("mute write sent before recovery")
					return nil
				}, notify); err == nil {
				t.Fatal("unconfirmed mute accepted before recovery")
			}
			if err := device.ChatSettings.PutMutedUntil(ctx, group, store.MutedForever, time.Now().Add(-time.Minute)); err != nil {
				t.Fatal(err)
			}
			// A fast response can arrive before SendPeerMessage returns.
			handler.HandleEvent(&events.AppStateSyncComplete{Name: appstate.WAPatchRegularHigh, Version: 42, Recovery: true})
			return whatsmeow.SendResponse{}, nil
		},
	}
	runMuteSync(ctx, true, recovered, transport, client.Log, func(ctx context.Context) error {
		return handler.finishMuteSync(ctx, client, notify)
	})
	if requests != 1 || !reflect.DeepEqual(published, []int64{muteUntilForever}) {
		t.Fatalf("got %d recovery requests and mute updates %v", requests, published)
	}
	if err := handler.changeChatMute(ctx, client, group.String(), unmuteChoice, applyUnmute, notify); err != nil {
		t.Fatal(err)
	}
	if !reflect.DeepEqual(published, []int64{muteUntilForever, 0}) {
		t.Fatalf("confirmed unmute did not publish: %v", published)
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
	device := newMuteTestDevice(t, ctx, container)
	client := whatsmeow.NewClient(device, nil)
	connID := AddConn(client, t.TempDir(), 0)
	t.Cleanup(func() { RemoveConn(connID) })
	handler := GetHandler(connID)
	// Startup cache discovery registers the IDs without any incoming alert.
	AddKnownChat(connID, pn.String())
	AddKnownChat(connID, group.String())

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
		if err := handler.finishMuteSync(ctx, client, notify); err != nil {
			t.Fatal(err)
		}
		readySince := handler.mutesReadySince.Load()
		if _, suppressed := handler.alertChatMute(group.String(), readySince-1000, notify); !suppressed {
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
	if _, suppressed := handler.alertChatMute(group.String(), deadline, notify); !suppressed {
		t.Fatal("desktop alert eligible before mute reconciliation")
	}
	reconcile(map[string]update{
		pn.String():    {pn.String(), lid.String(), 0},
		group.String(): {group.String(), "", -1},
	})

	unmuted := false
	changedAt := time.UnixMilli(deadline + 2000)
	put(group, time.Time{}, changedAt.UnixMilli())
	// Both alert kinds use this path. The app-state callback has not run
	// yet; the existing alias is unchanged but the new write must win.
	if until, suppressed := handler.alertChatMute(group.String(), handler.mutesReadySince.Load(), notify); suppressed || until != 0 {
		t.Fatalf("alert saw deadline %v and suppression %v after stored unmute", until, suppressed)
	}
	handler.HandleMute(&events.Mute{
		JID: group, Timestamp: changedAt, Action: &waSyncAction.MuteAction{Muted: &unmuted},
	}, notify)
	if goMute := got[group.String()]; goMute.until != 0 {
		t.Fatalf("live unmute after reconnect published %#v", goMute)
	}
	put(lid, store.MutedForever, deadline+3000)
	if until, suppressed := handler.alertChatMute(pn.String(), handler.mutesReadySince.Load(), notify); suppressed || until != -1 {
		t.Fatalf("alert saw deadline %v and suppression %v after stored alias mute", until, suppressed)
	}
	if until, suppressed := handler.alertChatMute("123@newsletter", 0, notify); suppressed || until != muteUntilUnknown {
		t.Fatalf("Channel alert incorrectly used chat mute: %v, %v", until, suppressed)
	}
	if until, suppressed := handler.alertChatMute("status@broadcast", 0, notify); suppressed || until != muteUntilUnknown {
		t.Fatalf("status alert incorrectly used chat mute: %v, %v", until, suppressed)
	}
	aliasStore := device.LIDs
	device.LIDs = unreadableLIDStore{aliasStore}
	put(pn, time.Time{}, deadline+4000)
	handler.HandleMute(&events.Mute{
		JID: pn, Timestamp: time.UnixMilli(deadline + 4000), Action: &waSyncAction.MuteAction{Muted: &unmuted},
	}, notify)
	if got[pn.String()].until != -1 {
		t.Fatal("unreadable alias replaced the last confirmed state")
	}
	device.LIDs = aliasStore
	if err := handler.finishMuteSync(ctx, client, notify); err != nil {
		t.Fatal(err)
	}
	if got[pn.String()].until != 0 {
		t.Fatal("reconciliation did not apply the stored unmute after alias lookup recovered")
	}
	device.ChatSettings = nil
	if until, suppressed := handler.alertChatMute(pn.String(), handler.mutesReadySince.Load(), notify); !suppressed || until != muteUntilUnknown {
		t.Fatalf("unreadable store did not gate desktop: %v, %v", until, suppressed)
	}
	if got[pn.String()].until != 0 {
		t.Fatal("unreadable store replaced the last confirmed state")
	}
}

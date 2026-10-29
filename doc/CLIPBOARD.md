Clipboard
=========
On supported platforms (macOS, X11, Wayland) nchat uses the system
clipboard. For other platforms, or custom behavior, one may configure below
parameters in `app.conf`.

**Note:** The examples provided below are mainly for reference, not useful
as actual configuration values (except the `File-based` examples), as the
main platforms should work with the built-in support in nchat.

### Terminal paste events (Kitty)

Kitty 0.44.1 and newer can notify nchat when you use the terminal's normal
paste action. For example, if Kitty maps Ctrl+V to `paste_from_clipboard`,
Ctrl+V works without changing Kitty's configuration or nchat's `paste` binding.

In a chat, pasted PNG, JPEG, WebP, and GIF images are sent immediately through
the SendMedia flow, including its caption and reply behavior. Pasted text is
inserted into the editor, never interpreted as shortcuts or sent automatically.
Text paste also works in dialog inputs and active list filters. Images are
ignored in dialogs, while editing an existing message, and in the chat sidebar.

Terminal paste uses the clipboard data supplied by the terminal, including its
primary selection, rather than the `clipboard_*_command` settings. The maximum
paste size is 64 MiB. Switching chats, changing input focus, or opening/closing
a dialog cancels pending pastes so delayed image data cannot be sent to a
different chat. Interrupted transfers time out after 30 seconds; retry paste
or use Ctrl+Q to cancel an unterminated terminal packet.

The terminal (and any terminal multiplexer in between)
must support paste-event mode 5522 and the OSC 5522 clipboard protocol.
Other terminals retain their usual behavior, and nchat's own `paste` shortcut
continues to read the system clipboard as before.

### clipboard_copy_command

Specifies a custom copy (and cut) command to be used instead of system
clipboard. Examples:

| Platform    | Command                                                   |
|-------------|-----------------------------------------------------------|
| File-based  | `tee ~/.clipboard`                                        |
| macOS       | `pbcopy`                                                  |
| Wayland     | `wl-copy`                                                 |
| X11         | `xclip -selection clipboard`                              |

### clipboard_has_image_command

Specifies a custom command for checking if the clipboard contains an image.
The command shall output `1` if image is present, otherwise `0`. Examples:

| Platform    | Command                                                   |
|-------------|-----------------------------------------------------------|
| Wayland     | `wl-paste --list-types \| grep -m1 'image/png' \| wc -l`  |

### clipboard_paste_command

Specifies a custom paste command to be used instead of system clipboard.
Examples:

| Platform    | Command                                                   |
|-------------|-----------------------------------------------------------|
| File-based  | `cat ~/.clipboard`                                        |
| macOS       | `pbpaste`                                                 |
| Wayland     | `wl-paste`                                                |
| X11         | `xclip -o -selection clipboard`                           |

### clipboard_paste_image_command

Specifies a custom image paste command to be used instead of system clipboard.
Examples:

| Platform    | Command                                                   |
|-------------|-----------------------------------------------------------|
| Wayland     | `wl-paste --type image/png`                               |

# Media players and audio streams

`AppMedia` (owned by `DockModel`) puts two kinds of sources on applications:

| Source | API | Used for |
|---|---|---|
| Media player | MPRIS, `org.mpris.MediaPlayer2.*` on the session bus (`MprisPlayers`) | track, position, transport, raising the window |
| Audio stream | PulseAudioQt `Context::sinkInputs()` (PulseAudio, or PipeWire through pipewire-pulse) | speaker badge, volume, mute |

`MediaSession` narrows this to the item whose preview is open. `BackgroundApps` turns players of
applications without a dock item into temporary ones, and `DockItemsModel` puts those behind the tasks, in front of a Trash item at the end.

## Threat model

These must hold:

- **A sandboxed application (Flatpak, snap) cannot appear as another one, or receive clicks meant for it.**
- **Remote content, such as the title of a web page, cannot load anything or change the layout of the dock.** Texts are
  plain, on one line and cut.
- **A broken or hostile peer cannot freeze the dock or grow its memory.**

**One accepted limit:** a sandboxed program that escapes the marks of pipewire-pulse (see below) can claim the process of
another application, and so put *its own audio streams* on that application's item. It gets no player controls and no clicks, and controls no other application. A click on the badge
mutes the application's own streams together with the foreign ones, and a new volume is set on all of them. Because the item
has one mute state and one level for all its streams (muted when all are, as loud as the loudest), the foreign stream also
affects those:

- It can show a badge, or a level, that is not the application's.
- A volume *step* starts from the loudest stream, so it can raise the application's own streams, but not above 100%.
- If it unmutes itself again and again, a click only ever mutes. The system's volume control still unmutes the application.

Out of scope is code that runs as the user without a sandbox. It can drive every application over D-Bus, choose its systemd
unit and its Wayland app ID, and trace other processes. Krema adds no heuristics against it: they would cost complexity
and stop nobody. A wrong match by *accident* is still a bug, though: anything ambiguous gets no controls.

## Who owns a source

`utils/mediaowner` decides in this order:

1. **Sandbox.** Media from a sandbox belongs to that application and nothing else.
2. **Window process.** The item with a window of the source's process, else of its nearest parent process in
   the same application unit (audio services of browsers and Electron, command line players in a terminal).
   Of several items sharing the process (a browser and its web apps), the window titled after the track, or none.
   Parents are kept with their start time (field 22 of `/proc/PID/stat`), which is checked again before a match: a parent can
   be gone and its ID belong to an unrelated window.
3. **Former window.** The application this very bus connection had a window of before (closed to the tray).
4. **systemd unit.** The application the unit in `/proc/PID/cgroup` is named after, if it is installed, not hidden and no
   terminal. The name is a hint about a process that is not confined; it never says that something is sandboxed.

`DesktopEntry`, `Identity`, bus names, `application.id` and icon names never place anything.

Names of sandboxes are compared exactly, because Flatpak IDs can differ in case only. For other applications the case of
window, launcher and unit may differ; `ownerOf()` settles that and answers with the name of the installed desktop entry, so
everything behind it compares exactly.

### Players

The bus names the process (`GetConnectionUnixProcessID` of the unique name). For a Flatpak that is its `xdg-dbus-proxy`, which
Flatpak starts with the application's `/.flatpak-info` in its root.

`process::readFacts()` reads the sandbox from there: `/proc/PID/root/.flatpak-info`, or the AppArmor label
(`snap.PACKAGE.APP`) for a snap. When either cannot be read, the sandbox is *unknown*, and the media belongs to nobody. Only a kernel without AppArmor
(`/sys/module/apparmor`) or a readable label of something else means "no snap".
The file can lie on a file system that blocks, so this runs on a worker thread, once per bus connection
(`process::FactsCache`).

### Audio streams

What a client says and what the server says about it arrive in the same property list. Observed with a client in a
Flatpak-like sandbox (bubblewrap) and one without, both claiming everything (PipeWire 1.6.10 and 1.6.12):

| Property of the *client* (`Stream::client()`) | Set by | Client can change it |
|---|---|---|
| `pipewire.sec.pid` | PipeWire, from the socket | never |
| `pipewire.access.portal.app_id`, `pipewire.client.access`, `pipewire.snap.id` | pipewire-pulse | before 1.6.12: value yes, remove no |
| `pipewire.access` | access module | yes, without a sandbox |
| `application.process.id`, `application.id`, `client.api`, `core.version` | client | yes |

Properties of the *stream* are all claims. PulseAudioQt passes the lists on unchanged. So `AppMedia::sourceOf()` uses:

- **`pipewire.sec.pid`** for native clients: their process, looked up like that of a player.
- For clients of the PulseAudio protocol that number is pipewire-pulse itself. It marks sandboxed clients with
  `pipewire.client.access`, and a client cannot take the mark off. **A marked client** belongs to the application in the mark,
  if the server is new enough to protect the value; otherwise to nobody (`marksAreGenuine()`).
- **A client without a mark** is not confined. Its `application.process.id` counts if that process exists here, runs
  the program in `application.process.binary` and is not sandboxed itself. The second test is against accidents: process
  numbers from a container or another computer mean other processes here.
- PulseAudio itself marks nobody, so its streams get no badge and no volume.

#### In the source of PipeWire

Checked for 1.2.7 (Ubuntu 25.04), 1.4.2 (Debian 13), 1.4.7 (Ubuntu 25.10), 1.4.10, 1.6.2 (Ubuntu 26.04, Fedora 44) and 1.6.12:

| Fact | Where |
|---|---|
| The daemon sets `pipewire.sec.pid` from `SO_PEERCRED` | `module-protocol-native.c`: [1.2.7](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.2.7/src/modules/module-protocol-native.c#L618), [1.4.2](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.4.2/src/modules/module-protocol-native.c#L634), [1.6.12](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.6.12/src/modules/module-protocol-native.c#L623) |
| It refuses every update of `pipewire.sec.*`, and changing or removing any other `pipewire.*` value | `check_client_property_update()` in `impl-client.c`: [1.2.7](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.2.7/src/pipewire/impl-client.c#L172), [1.4.2](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.4.2/src/pipewire/impl-client.c#L176), [1.6.12](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.6.12/src/pipewire/impl-client.c#L184) |
| pipewire-pulse sets the marks before it reads anything from the client | `server.c`: [1.2.7](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.2.7/src/modules/module-protocol-pulse/server.c#L487), [1.4.2](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.4.2/src/modules/module-protocol-pulse/server.c#L505), [1.6.12](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.6.12/src/modules/module-protocol-pulse/server.c#L514) |
| It ignores `pipewire.*` from clients, in 1.6.12 but not in 1.6.11 | `read_props()` in `message.c`: [1.6.12](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.6.12/src/modules/module-protocol-pulse/message.c#L132) |
| Each of its connections states its own `core.version`, unless the client sent one | `fill_core_properties()` in `context.c`: [1.2.7](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.2.7/src/pipewire/context.c#L110), [1.4.2](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.4.2/src/pipewire/context.c#L110), [1.6.12](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.6.12/src/pipewire/context.c#L111) |

pipewire-pulse has **no connection of its own that is always there**. The ones it usually has come from modules in `pulse.cmd`
of `pipewire-pulse.conf`, which users can remove. So `marksAreGenuine()` needs at least one connection *without a mark*
that states 1.6.12 or newer, and none that states less. Krema's own connection is such a one. A client in a sandbox always has
a mark, so it can lower the answer to "no" but never raise it.

A program can escape pipewire-pulse's Flatpak check only where the server may not look into its root
([`flatpak-utils.h`](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/1.6.12/src/modules/flatpak-utils.h)): with a setuid `bwrap` instead of user namespaces, if it also makes
itself undumpable. It then passes for unconfined in all of PipeWire. See the accepted limit in the threat model.

A snap's mark names the package only; its main application (`PACKAGE_PACKAGE`) is assumed. On a kernel without AppArmor's
socket mediation neither PipeWire nor Krema can tell a snap from an unconfined program.

## Rules

- **Never wait for a player.** `QDBusInterface`, `QDBusReply` from `call()` and `QDBusConnection::connect()` with a
  well-known name all block on the bus or on the player. Use `asyncCall()`, and connect signals with the unique owner name.
- **One request of a kind at a time.** Further ones are folded into one that follows the answer. A relative `Seek` that waits
  is dropped when the track changes.
- **Count signals before reading them.** The match rule names the interface (`arg0`), so the bus drops other changes. Slots take
  the bare `QDBusMessage`; dictionaries are read entry by entry, at most 64 of them, and values of unknown keys (such as a
  picture in `mpris:artUrl`) are not read at all. A connection that sends more than 100 signals or 256 KiB of text that had to be read
  per second is left alone for 5 seconds: no signals, and no question is sent to it, not even one that waits or is due for a
  repeat, whatever names it takes meanwhile. After that everything is asked for once.
- **Every `beginMap()`, `beginArray()` and `beginMapEntry()` needs its end, also after an early stop.** `QDBusArgument` otherwise
  leaks the nested reader and with it the whole message.
- **A limit of the platform:** the size of one message and of the queue is not Krema's to choose. The bus accepts messages up to its
  `max_message_size` (the D-Bus protocol allows 128 MiB), QtDBus receives and queues them before a slot runs, and it copies a wanted text before its
  size can be seen. One huge message therefore costs its size once. The budget above stops the next one.
- **Answers can be older than signals.** A player may take its time to answer `GetAll`. Properties signalled since the
  question are kept, and a position read before a seek, pause or track change is asked for again.
- **Limits:** 32 players, 4 names per connection, 64 streams, 4 background items, texts cut to 256 characters.
- **Commands go to the unique name** of the shown player. A button press remembers the player, a held slider the track.
- **Texts are `Text.PlainText`.** `mpris:artUrl` is not used: no image or address from a player is ever loaded.
- **Watch names with `org.mpris.MediaPlayer2*`.** `QDBusServiceWatcher` accepts a trailing `*` and lets the bus filter;
  watching `NameOwnerChanged` for every service wakes the dock whenever any program starts.
- **`Position` is not signalled.** It is read when the popup opens and after a change, then extrapolated with `Rate`.
  Players emit `Seeked` for jumps.
- **`SetPosition` needs a valid track object path.** Otherwise use the relative `Seek`.
- **`PlayPause` is an error without `CanPause`.** Use `Play`.
- **A paused player often closes its stream.** The speaker button stays in place, disabled, so nothing moves.
- **Do not trust numbers from players.** `Position`, `mpris:length` and `Rate` can be negative, huge or not finite.
- **Plasma Browser Integration** publishes a second player for the same browser and names the browser process in `kde:pid`.
  The claim counts if that browser is a parent of the integration's process; the browser's own player is then left out.
